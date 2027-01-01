# 解算模块对接

## 数据流与线程

[CalculationControl](../../src/calculation/CalculationControl.h) 在调用线程接收请求，解算线程上的 Worker 轮询最新波长或 IMU 快照。默认轮询间隔 10 ms，耗时较长时可能跳过中间帧。实时波长通过协议层逐帧通知独立录制。实时应变和自由度通过解算线程的直接连接写入，详见[数据存储对接](storage-integration.md)。

自动模式使用输入仓库。无仓库的手动输入可调用 `submitFrame()`。统一回放按数据来源调用 `submitReplayFrame()`、`submitReplayStrain()` 或 `submitReplayDofs()`，绕过实时录制。工作台在回放期间停止实时轮询。

## 模型输入与结果输出

[MeshGeometry](../../src/core/models/MeshGeometry.h) 按模型顶点顺序保存 `pointIds` 和 `positionsMm`，坐标为毫米。ID 必须非负且唯一。连续零基 ID 直接映射到索引，稀疏或重排 ID 通过 `indexOf()` 查找。导入坐标数组时调用 `finalize()`，小型示例可使用 `fromPoints()`。

```cpp
#include "calculation/CalculationControl.h"
#include "core/models/DeformationResultAccessor.h"

void attachMesh(fosd::Calculation::CalculationControl &calculation, QObject *receiver) {
    using namespace fosd;
    QObject::connect(&calculation, &Calculation::CalculationControl::resultReady,
                     receiver, [](const core::CalculationResultPtr &result) {
        std::array<double, 3> position{};
        if (result && core::DeformationResultAccessor::deformedPositionById(
                          *result, 25, 1.0, position)) {
            // 点 25 在实际尺度下的变形坐标，单位 mm。
        }
    });
    calculation.setModel(core::MeshGeometry::fromPoints(
        {{0, {100., 200., 0.}}, {25, {250., 150., 0.}}}));
}
```

[CalculationResult](../../src/core/models/CalculationResult.h) 共享原始几何，记录源帧、算法 ID、模型与配置版本。FBG 结果可带应变，`nodeDofs` 保存算法自由度。接收端应按版本过滤过时结果。

- CPU 结果的 `flatDisplacementsMm` 按顶点顺序连续存放 dx、dy、dz。每帧从原始坐标出发计算变形位置。
- GPU 延迟帧的 `gpuDeferredPoints` 为真，完整位移数组可为空。使用 [DeformationResultAccessor](../../src/core/models/DeformationResultAccessor.h) 按 ID 查询，显示倍率只影响显示坐标。全场统计通过 `statistics` 获取，按需计算。
- 少量外部点由 `setExternalPoints()` 单独注册，位移保存在 `externalDisplacementsMm`。这组点独立于模型顶点顺序。

## IMU 相对位移

`ImuBSpline`、`ImuLagrange1m` 和 `ImuQ81m` 从姿态求解位移时都需要参考帧。选定方案并载入匹配模型后，在基准状态下将完整 IMU 快照交给 `setImuReference()`。等待配置确认后再解算。未建立参考帧时，IMU 回放可更新姿态标记，无法根据四元数重构位移。

### IMU 安装顺序标定

B 样条使用 `sensorAddresses`，Lagrange 与 Q8 共用 `membraneSensorAddresses`。两组按安装位置保存地址。以下示例交换 B 样条首行前两只 IMU。

```ini
[calculation.imu]
sensorAddresses=81, 80, 82, 83, 84, 85, 86, 87
```

在 `config/parameters.ini` 或 `FOSD_CONFIG_FILE` 指定的文件中设置后，重启应用即可加载。后端也可用 `CalculationControl::setImuMountingOrder(order)` 异步提交，成功保存后发出 `imuMountingOrderAccepted(revision, changed)`。地址 `80`–`87` 必须各出现一次，校验或保存失败时通过 `errorOccurred` 报告 `imuMountingOrder`。

采集与录制保留总线地址。安装顺序变更后，工作台停止当前 IMU 解算并清除旧结果，需重新采集参考帧。重复提交相同顺序保留现有参考帧。

## 标定输入与算法调用

`CalculationConfiguration` 通过 `setConfiguration()` 异步提交；成功发送 `configurationAccepted(revision)`。模型通过 `setModel()` 提交，成功发送 `modelAccepted(revision)`。错误使用 `errorOccurred(CalculationError)`，包含 operation、message、sourceRevision；非法更新不替换已生效的模型或配置。正确更新会重新计算当前最新输入。

HYY 与三通道机翼按下式换算，`source = channelIndices[j]`。YZX 五梁在配置波长校正后同时校正实测与参考波长，使用 `YzxFiveIFE::directional()` 计算方向应变。

```text
calibratedWavelength[source] = wavelength[source] * calibrationFactors[j] + calibrationOffsets[j]
calibratedStrain[source] = calibrationFactor * (calibratedWavelength[source] - originalWavelength[source]) / A + B
strain[j] = calibratedStrain[channelIndices[j]]
```

`originalWavelength` 与输入记录数量必须完全相同；`channelIndices` 是解析器 records 的零基位置索引，不是设备通道号。应用必须保证参考波长、映射和输入记录身份、顺序一致；若设备更改通道/传感器排列，应同步更新配置。通道映射可以选择输入的子集，输出数量等于映射数量。

`CalibrationChannelData::calibrationOffsets` 是每个传感器的波长偏置，与映射、波长倍率按输出位置 `j` 对齐，单位为 nm。波长校正先于全局应变方程执行，`B` 仍是应变方程的全局项。偏置默认空数组，计算时等价于全部为零。显式提供偏置时长度必须与 `channelIndices` 一致，且所有值必须有限。源通道重复、长度不匹配、NaN/Inf 均拒绝配置。

```cpp
fosd::Calculation::CalculationConfiguration configuration;
// 同时设置有效的参考波长、calibrationFactor、A/B。
configuration.strainCalibration.originalWavelength = {1000, 2000, 3000};
configuration.strainCalibration.calibrationFactor = 2;
configuration.strainCalibration.A = 4;
configuration.strainCalibration.B = 3;
configuration.channelCalibration.channelIndices = {2, 0};
configuration.channelCalibration.calibrationFactors = {2, 3};
configuration.channelCalibration.calibrationOffsets = {1.5, -0.25};
calculation.setConfiguration(configuration);
// 输入 {1002, 2004, 3006}，校准波长为 {3005.75, 2004, 6013.5}。
// 按 {2, 0} 重排后的应变为 {1509.75, 1005.875}。这是标定算例，未配置完整模型输入。
```

单独使用标定器时通过 `setCalibrationChannelData()` 设置上述结构，再调用 `checkPara()`；setter 沿用整体赋值行为，校验在显式检查和计算入口执行。使用 `CalculationControl::setConfiguration()` 时，解算线程先校验、持久化完整配置，再激活；非法更新不改变已生效的配置或 INI。`calibratedWavelengths` 保留波长校正后的原始顺序，`calibratedStrains` 保留应变方程输出，`selectedStrains`、IFE 输入、结果 `strains` 和存储的应变帧按 `channelIndices` 重排。清空 `calibrationOffsets` 可取消所有波长偏置。

INI 使用 `[calculation]` 下的 `channelCalibration.calibrationOffsets` 字符串列表，单位为 nm。源码默认模板为空列表 `@Invalid()`；构建部署后只写运行时 `parameters.ini`。旧文件缺少该键时，`ParameterStore::initialize()` 补入零偏置默认值，保留已有基线、映射及比例；`read()` 只读取，不负责补齐。前端按当前 FBG 算法显示传感器行数，HYY 为 12 路，三通道机翼为 3 路，YZX 五梁为 30 路，每行独立配置源波长序号、波长倍率和 nm 偏置。

`A` 必须有限且非零；B、所有波长、因子、偏置和标定结果必须有限。波长与因子要求正数，偏置没有正数限制。参数采用 double，初始化会恢复默认系数 0.00075、清空参考、映射和偏置，并将 A/B 复位为零。未配置状态不能计算。

`CalculationConfiguration` 的标定数据由 `strainCalibration` 和 `channelCalibration` 提供，算法切换使用 `selectReconstructionMethod()`。IFE 作为黑箱调用，不再提供自由度映射、约束值或矩阵维度等业务配置；算法内部数据直接从计算接口传递到插值接口。控制层不会试算、检查或拒绝算法的中间数组，也不验收算法或插值的物理正确性。

保留的检查只针对模块边界：波长快照及其记录数量、标定参数、输入坐标格式和有限性，以及最终位移和更新坐标的有限性。模型点的算法适用域不作为输入模型的通用准入条件。

## 扩展、构建与生命周期

新增算法只需实现 `IFrameIFE` 的调用接口，通过无参 `IFEFactory()` 注入。工厂在解算线程创建算法，无需调用者了解矩阵、自由度数目或初始化过程：

```cpp
virtual QString IFEId() const = 0;
virtual NodeDofs calculateDofs(const Strain &strain) const = 0;
virtual Displacement calculateDisplacement(const Point3D &point,
                                           const NodeDofs &dofs) const = 0;
```

`initMatrix()` 等初始化方法属于算法类的私有实现，基类不暴露。两个计算函数不接收错误字符串，不格式化错误、不记录日志、不发送信号。支持静态权重的算法可实现 `compileModelWeights()`。CPU 可批量求值，GPU 可延迟到绘制时求值。未编译权重时按点调用插值接口。

HYY 保留原有数值实现，去除内部维度、缺项及约束配置的验收。容器默认取值属于实现细节，不要求上层提供约束参数；不能将默认取值解释为已经验证的物理约束。后续替换算法仅需适配上述接口。

core 只使用实际 VTK 的 `vtkType.h` 及其配置头文件来定义 `vtkIdType`，不链接渲染库、不创建 VTK 对象。Windows 默认使用随仓库提供的 VTK 9.7 头文件；可用 `FOSD_VTK_TYPES_INCLUDE_DIR` 覆盖。后续可视化模块应使用同一套 VTK 类型配置，以免点 ID 宽度不一致。

主程序已按 protocol → calculation 顺序创建对象，反向析构先停止解算线程。控制器必须在创建它的调用线程析构；析构等待已提交到工作线程的任务执行，停止轮询，关闭同线程存储，最后退出线程。外部采集应先停止提交新任务；尚未转发到解算/存储的通知不在排空范围。不要从解算 Worker 自己析构控制器。

```powershell
cmake --build --preset fosd-widgets-full-release
ctest --preset fosd-widgets-release -R "test_(calculation|deformation_weights)$"
```

`test_calculation` 验证标定输入、输入输出边界、任意算法内部数组可透传、配置时不试算、全部点遍历、毫米换算、旧结果不可变、最终输出异常时整帧回退、真实 UDP→protocol→calculation 链路、主线程不调度时继续解算、并发读取及线程销毁。不再验证矩阵维度、自由度映射及算法物理正确性。
