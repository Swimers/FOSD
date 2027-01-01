# 数据存储模块对接

## 解调仪与 IMU 独立录制

[CalculationControl](../../src/calculation/CalculationControl.cpp) 创建两个独立的存储控制器，分别通过 `interrogatorStorage()` 和 `imuStorage()` 访问。两个 Worker 和解算 Worker 共用解算线程，分别持有写入器、会话状态和进度。应用在创建控制器的线程发出请求，通过信号确认每个会话的状态。

| 数据 | 实时入口 | 写入方式 |
| --- | --- | --- |
| 波长 | `ProtocolControl::frameParsed` → `InterrogatorStorageControl::writeWavelengthFrame` | 按源帧版本合并，独立于解算轮询频率 |
| 应变 | `CalculationWorker::liveCalibratedReady` → `InterrogatorStorageWorker::writeCalibratedData` | 优先使用 `selectedStrains`，为空时使用 `calibratedStrains` |
| 节点自由度 | `CalculationWorker::liveResultReady` → `InterrogatorStorageWorker::writeResult` | 提取算法标识、源帧信息与 `nodeDofs`，不缓存整份网格结果 |
| IMU | `ProtocolControl::imuSampleReady` → `ImuStorageControl::writeSample` | 单地址样本到达即分流，无需等待一轮 8 路数据 |

[工作台](../../ui/FOSD-Classic-QWidgets/model/WorkbenchModel.cpp) 已连接波长和 IMU 实时信号。解算结果的两条直接连接由 `CalculationControl` 内部建立。接入新界面时避免重复连接。无输入仓库的 `submitFrame()` 也会转交对应存储入口。文件回放使用 `submitReplayFrame()`、`submitReplayStrain()` 或 `submitReplayDofs()`，不会将回放结果写回实时录制。

## 配置与调用

以下示例用于自行装配协议和解算模块的程序。调用方提供有效路径，保持两个控制器存活，并在调用前连接状态通知。

```cpp
#include "calculation/CalculationControl.h"
#include "protocol/ProtocolControl.h"

void startRecording(fosd::protocol::ProtocolControl &protocol,
                    fosd::Calculation::CalculationControl &calculation,
                    const QString &framePath, const QString &imuPath) {
    using namespace fosd;
    auto &frames = calculation.interrogatorStorage();
    auto &imu = calculation.imuStorage();
    QObject::connect(&protocol, &protocol::ProtocolControl::frameParsed,
                     &frames, &storage::InterrogatorStorageControl::writeWavelengthFrame,
                     Qt::UniqueConnection);
    QObject::connect(&protocol, &protocol::ProtocolControl::imuSampleReady,
                     &imu, &storage::ImuStorageControl::writeSample, Qt::UniqueConnection);

    storage::InterrogatorStorageConfig fbg;
    fbg.path = framePath;  // 例如 D:/Data/run.csv
    fbg.format = storage::StorageFormat::Csv;
    fbg.fields = storage::InterrogatorField::Wavelength | storage::InterrogatorField::NodeDof;
    frames.start(fbg);

    storage::ImuStorageConfig sensors;
    sensors.path = imuPath;  // 例如 D:/Data/run-imu.sqlite
    sensors.format = storage::StorageFormat::SQLite;
    sensors.fields = storage::ImuField::Address | storage::ImuField::Quaternion;
    imu.start(sensors);
}
```

[字段与枚举](../../src/config/interfaces/CoreParameters.h)分别对应 `[storage.interrogator]` 和 `[storage.imu]`。两者都包含 `format`、`precision`、`path` 和 `fields`。`Compact` 与 `Full` 控制输出精度。配置需通过校验，路径可用后在启动过程中持久化。工作台另存自动命名、目录和自定义文件名等偏好，见[核心参数](core-parameters.md)。

## v2 数据与文件格式

| 项目 | 解调仪 | IMU |
| --- | --- | --- |
| 格式标识 | `fosd.interrogator.v2` | `fosd.imu.v2` |
| 时间 | `ts_ms`，相对会话开始的毫秒数，起点为 `start_utc` | `ts_utc`，样本 UTC 时间 |
| 可选字段 | `Source`、`Wavelength`、`Strain`、`NodeDof` | `Address`、`Quaternion` |
| CSV | 同一帧的选定字段占一行 | 每个地址一个文件，如 `run_0x50.csv` |
| SQLite | `interrogator_frames` 表 | 同一数据库按地址分表，如 `imu_0x50` |

解调仪的 [InterrogatorFrameAssembler](../../src/storage/session/InterrogatorFrameAssembler.cpp) 按源帧版本合并异步到达的记录。后续帧完成、队列达到上限或停止录制时，较早的未完成帧也会被取出。正常写入前先等待完整行确定列布局，布局锁定后缺失的结果可留空。不要假设每个波长帧都完成了解算。切换算法或改变通道布局前先停录，另开文件，避免列数与当前布局不符。

[解调仪格式](../../src/storage/formats/InterrogatorFormat.cpp)用 `wl_*`、`eps_*` 和 `dof_*` 存放波长、应变和自由度。重建位移时需要相匹配的算法与模型。CPU 全量帧与 GPU 延迟帧共用自由度存储路径。仅勾选数据源不能恢复变形。

[ImuAddressRouter](../../src/storage/session/ImuAddressRouter.cpp) 按样本地址延迟打开对应文件或数据表。需要姿态回放时保留四元数。IMU 位移重构还需要匹配的模型、安装顺序和有效参考帧。文件选择、时序对齐与录制互斥见[统一回放指南](../user-guides/deformation-replay.md)。

## 状态、错误和关闭

两个控制器都提供 `start()`、`flush()`、`stop()`。`started` 表示会话启动，文件或表可能要等首批数据到达才能建立。用 `batchWritten` 与 `progressChanged` 观察写入情况，等待 `stopped` 后再使用输出文件。

遇到 `errorOccurred(StorageError)` 时记录操作名、路径、消息和源版本。检查目录权限、磁盘空间、文件格式及列布局。写入器会拒绝不兼容的旧文件，请保留原文件，改用新路径。排查后显式重新启动对应会话。

关闭时先停止提交新数据，等协议通知转发完毕，再分别停止录制。`CalculationControl` 在退出解算线程前关闭两套存储。尚未转发到存储入口的通知不在排空范围内。

## 验证

```powershell
cmake --preset fosd-widgets
cmake --build --preset fosd-widgets-full-release
ctest --preset fosd-widgets-release -R 'test_(storage|replay|end_to_end|workbench_main)$' --output-on-failure
```

重点检查独立启停、CSV 与 SQLite 布局、缺帧合并、IMU 分流、回放不回写和旧格式拒绝。
