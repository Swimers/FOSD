# 全网格 QMap 扁平化迁移执行计划

**执行顺序：先固定功能基线，再统一顶点索引和结果读取，最后停写旧映射。** 每个阶段独立提交、可构建、可回退。只要出现错点、错帧、数值超差或功能缺失，就暂停切换并保留上一个可用版本。

基线为 `df1163a`，计划日期为 2027-01-01。本文只规划迁移，未改动业务代码。工作范围限于原始网格、逐帧位移、内建标量及其消费者。重构公式、传感器标定、GPU 插值公式、文件格式和采集调度保持不变。线程池、求解器和 GPU 权重压缩另行评估。

## 1. 目标与边界

[当前计算发布路径](../../src/calculation/CalculationControl.cpp#L550) 在 CPU 权重求值之后，又逐点生成 `displacementMap` 和 `deformedModel`。迁移完成后，模型加载只建立一次坐标和索引，CPU 每帧保留一份连续位移，GPU 延迟帧保留自由度和共享权重。每百万点可省去两份共约 48 MB 的双精度数值及其容器开销。此数值不含 VTK 显示缓冲和权重表。

| 数据 | 迁移目标 | 兼容方式 |
| --- | --- | --- |
| 静态原始坐标 | 新增只读 `MeshGeometry`，以 `QVector<std::array<double, 3>>` 连续保存毫米坐标 | 保留旧 `setModel(ModelData)` 和 `setRawPointMap()` 入口，在导入时转换一次。新增内部接口传递共享几何对象 |
| 动态三维位移 | 复用 `CalculationResult::flatDisplacementsMm` 的 `std::vector<double>`，长度为 `3N` | CPU 编译权重和原始算法都写同一布局。GPU 延迟帧允许为空 |
| 变形后坐标 | 真实位置为 `p + u`，显示位置为 `p + scale × u` | 每次基于原始坐标，按需计算。缩放不改变真实位移、统计值或存储内容 |
| 标量 | 内建 X、Y、Z、幅值直接写连续标量缓冲或 VTK 数组 | 自定义 `PointScalarField` 保留按 ID 输入和版本校验，字段变化时按顶点顺序转换一次 |
| 外部点 | 保留 `PointMap`、`externalDisplacementMap` 与 `externalDeformedModel` | 外部点与网格点分开查询，保留相同编号、域外点及无效值的原有处理 |

### 必须维持的约束

- **点号与顺序。** `PointId` 保持非负 64 位。STL 使用 VTK 顶点顺序，旧映射输入保留原有遍历顺序。只在逐项确认 `id == index` 后直接下标访问。稀疏点号使用 `pointIds[index]` 及反向查询表，找不到时明确失败。禁止用最大 ID 分配数组，禁止把业务 ID 直接传给 VTK。若 VTK 顺序与输入不同，加载时一次性重排或显式建立置换。
- **权重与索引。** 坐标、权重行、位移、标量及 VTK 顶点必须逐点对齐。[现有单点查询](../../src/core/models/DeformationWeights.cpp#L45) 的二分查找依赖 ID 有序。保留该前提，或改用统一的反向索引；测试用同点数、不同顺序的模型暴露错位。
- **单位和有效性。** 原始 `calculateDisplacement()` 返回米，仅在写入时乘 1000。编译权重已输出毫米。检查 `3N`、索引类型和缓冲长度，拒绝空模型、非法坐标、重复 ID、错误维数与非有限结果。CPU 全场任一点失败不发布半帧。GPU 延迟帧按既有契约验证自由度、模型和权重有效性。
- **帧一致性。** 保持 `shared_ptr<const ...>` 发布，校验模型、配置、算法与结果版本。模型切换后不得用新索引读取旧帧，已有读取者持有的旧快照仍有效。保留实时与回放信号隔离。

## 2. 分阶段执行清单

### M0　固定基线与测试样本

- [ ] 保存基线提交、构建参数、测试结果及样本清单。选取 HYY、Wing3、YZX、IMU B-Spline、Lagrange、Q8 六种算法各一组有效输入，另保留未实现权重编译的测试算法。
- [ ] 对同一模型和自由度，按业务 ID 记录原始坐标、三轴位移、真实变形坐标、极值、关键点及外部点结果。用旧算法直接求值作独立参照。选定相机、倍率、色域，留存图像及预期拾取 ID。
- [ ] 记录 1 万、10 万和可承载的 100 万顶点下各阶段耗时和内存。记录方法见第 4 节。

**通过条件**　原版本能重复得到一致的参照结果。已知失败单独登记，不能把新增失败计入旧问题。

### M1　引入连续模型和公共索引

- [ ] 在 [核心模型](../../src/core/models/ModelData.h) 增加 `MeshGeometry`、只读共享指针和受检的双向索引接口。不要直接替换 `ModelData = PointMap`，避免改动外部点及旧函数签名。
- [ ] 改造 [MeshManager](../../src/visualization/mesh/MeshManager.cpp)、[CalculationControl](../../src/calculation/CalculationControl.h) 和 [WorkbenchModel](../../ui/FOSD-Classic-QWidgets/model/WorkbenchModel.cpp)，新旧入口共用校验和转换。更新 Qt 信号、槽、元类型注册和相关 CMake 源文件清单。
- [ ] 迁移 [IFrameIFE](../../src/calculation/interfaces/IFrameIFE.h)、[WeightCompiler](../../src/calculation/WeightCompiler.h)、全部权重编译实现及 [YZX 几何匹配](../../src/calculation/fbg/YzxFiveIFE.cpp#L254)。新实现直接遍历连续坐标，旧接口适配到同一实现，旧算法无法编译时仍可走原始插值。

**通过条件**　旧入口和连续入口在相同样本上生成一致的点号、坐标和逐点求值。验证节点 0、末点、稀疏 ID、接近 `qint64` 上限的 ID 及未知 ID。切换模型后重建权重，旧模型不得被就地修改。

### M2　先迁移所有读取方

- [ ] 新增 `DeformationResultAccessor`，提供按下标、按业务 ID 取位移，以及取真实或显示坐标的接口。单点读取依次支持连续数组、GPU 延迟帧的 CPU 单点求值及旧映射。对格式错误的帧直接报错，禁止用旧数据掩盖损坏。
- [ ] [VisualizationControl](../../src/visualization/VisualizationControl.cpp#L274) 按帧类型校验，移除对所有非延迟帧都要求完整映射的假设。[DeformationRenderer](../../src/visualization/render/DeformationRenderer.cpp#L49) 直接读连续数组，复用可写顶点缓冲，保证首次显示、重置和倍率变化一致。
- [ ] [ScalarColorMapper](../../src/visualization/render/ScalarColorMapper.cpp#L83) 直接遍历连续位移生成内建标量，保留自定义场、归一化与手动色域。[ResultMetricText](../../ui/FOSD-Classic-QWidgets/common/ResultMetricText.h) 支持连续帧，不因旧映射为空显示缺失值。已有 GPU 延迟统计必须继续可用。
- [ ] 迁移 [PointPicker](../../src/visualization/interaction/PointPicker.cpp)、[KeyPointManager](../../src/visualization/marker/KeyPointManager.cpp)、[WorkbenchMarkers](../../ui/FOSD-Classic-QWidgets/model/WorkbenchMarkers.cpp) 和显示点详情。覆盖最近顶点、点选、关键点标注、原始坐标和位移切换。

**通过条件**　分别注入仅含旧映射、仅含连续数组、仅含自由度与编译权重的三类合法帧，按第 3 节对照。连续帧测试必须主动清空旧映射，避免测试误走兼容路径。

### M3　切换计算发布路径

- [ ] 在 [publishResult](../../src/calculation/CalculationControl.cpp#L550) 将已编译 CPU 路径直接写入 `flatDisplacementsMm`。未编译路径预分配 `3N` 个元素，按顺序写入。两条路径保留位移、真实坐标有限性和错误点号检查。
- [ ] 正常 GPU 延迟帧不创建 CPU 全场数组。运行时失效时，按该帧的几何、权重和自由度只求一次 CPU 全场结果，由几何、着色、拾取和统计共享。失败则保留上一有效显示并报告错误。
- [ ] 仅在测试或显式诊断模式并行生成旧格式作逐点对照。生产默认停写两份全网格映射。原有字段若仍需对外兼容，由显式适配器按需生成，不在热路径隐式重建。

**通过条件**　CPU 只发布一份全场位移，GPU 正常发布不含全场数组，旧映射为空时全链路可用。验证结果仓库中历史快照不变，实时帧正常录制，回放绝不重新写入实时存储。

### M4　清理旧依赖并交付

- [ ] 全仓核对 `displacementMap`、`deformedModel`、`ModelData` 和 `PointMap`。仅保留明确列出的旧接口、外部点与兼容测试。静态几何的旧映射按需提供，避免模型加载后长期并存两份原始坐标。
- [ ] 将原来直接检查映射的测试迁移为逐点行为断言，保留独立旧格式兼容测试。先核实对外接口使用者，再决定是否移除旧字段。回退窗口内保留可构建的旧发布实现或对应版本。
- [ ] 执行完整回归和性能复测，记录差异、目标平台及残余风险。功能与精度通过后再评估性能收益。

**通过条件**　下表用例均有证据，无新增失败或未解释的跳过。性能记录能区分计算、发布、销毁和渲染。交付记录包含可回退版本。

## 3. 迁移前后功能对照

每项使用相同输入、版本、显示参数和设备分别运行基线与候选版。表中列出应覆盖的场景，现有测试未覆盖的部分在相应阶段补齐。

| 验收项 | 场景 | 必须满足的结果 |
| --- | --- | --- |
| 模型与 ID | 连续、稀疏、极大 ID，同点数不同顺序，加载、卸载、预览和重载 | 坐标及拓扑对应正确，未知 ID 不落到点 0，旧帧不覆盖新模型 |
| 六种算法与原始回退 | 参考帧、正常形变、单元边界、无权重实现 | 逐 ID 比对三轴位移、真实坐标及极值，保留置零、参考帧和域外规则 |
| 显示与拾取 | 1、10、50 倍，连续换帧、暂停、重置，点选和关键点 | 原始坐标不变，无累积变形；命中 ID、标注和显示坐标一致，真实位移不随倍率变化 |
| 着色与统计 | X/Y/Z、幅值、绝对值、归一化、物理色域、手动范围、常量场、自定义场 | 标量与图例一致，最大位移与独立计算一致，错误版本的自定义场被拒绝 |
| GPU 与故障恢复 | CPU、可用的 GL 3.3 与 GL 4.3 路径，探测失败，提交后模拟上传失败 | 正常路径数值一致，回退后所有消费者使用同一帧；无半帧、空白或串帧 |
| 外部点与错误输入 | 内外点同号、域外点、NaN/Inf、长度不符、非法索引 | 外部无效点按原规则跳过，主网格错误可定位，上一有效帧不被覆盖 |
| 存储和回放 | CSV、SQLite，实时录制、自由度回放、暂停、单步、拖动、停止 | 文件字段及顺序、算法 ID、自由度、源帧关联一致，回放不触发实时写盘 |
| 并发与切换 | 持有旧快照时发布新帧，快速切换模型、算法和配置 | 无悬空指针、越界或旧快照变异，错误帧和过期帧不进入当前显示 |

沿用 [权重精度测试](../../test/deformation_weights_tests.cpp#L100) 现有样本的最大绝对误差阈值，CPU 双精度为 `1e-11 mm`，模拟单精度为 `1e-3 mm`。真实 GPU 另按 [几何渲染测试](../../test/gpu_deformation_tests.cpp) 和 [标量着色测试](../../test/gpu_scalar_color_tests.cpp) 的各自阈值验收。禁止通过放宽阈值、删除断言或仅比较总和来掩盖错位。

## 4. 执行命令与证据

在仓库根目录按项目 Qt、VTK 和 MSVC 配置执行。每次切换版本先构建对应源码，再运行相同测试。以下命令适用于当前 Windows 预设。

```powershell
cmake --preset fosd-widgets
cmake --build --preset fosd-widgets-full-release
ctest --preset fosd-widgets-release -j 1 -R '^test_(calculation|deformation_weights|imu_membrane|storage|replay|end_to_end|visualization|gpu_deformation|gpu_scalar_color|gpu_interaction|keypoint_interaction|scene_environment|workbench_model|workbench_markers|workbench_main)$' --no-tests=error --output-on-failure
```

切换默认路径前及最终交付前，另运行完整回归。

```powershell
ctest --preset fosd-widgets-release -j 1 --no-tests=error --output-on-failure
rg -n 'displacementMap|deformedModel|ModelData|PointMap' src ui test
```

- **本次基线**　2027-01-01 在 `df1163a` 工作区使用已有 Release 构建运行上述筛选测试，15 组全部通过，耗时 69.47 秒。未重新编译，未执行迁移。实施时仍须用干净构建留存 M0 对照输出，核对筛选清单未漏测。
- **故障注入**　探测阶段可用已有 `FOSD_FORCE_GPU_TIER=cpu` 和 `FOSD_FORCE_SHADER_FAIL=1` 分别验证降级。仅在测试子进程内设置。运行时上传失败要另加测试替身或故障注入点，不可用启动降级代替。没有相应设备的场景标为待验证。
- **性能对照**　同机、同模型、同自由度、同色域、同编译选项，预热后每组至少记录 300 帧。分别报告插值、结果构建、旧帧释放、显示提交的 P50/P95、每帧分配次数和进程峰值内存。正常 CPU 帧不得出现逐顶点的映射分配。若性能退化超出重复运行波动，调查后再切换。

## 5. 回退与签收

M1、M2 保留旧发布路径。M3 切换后若出现回归，先恢复旧发布实现，继续使用可读两种格式的消费者。M4 删除兼容代码后，整组回退至最近验收通过的构建，避免新生产者搭配只读旧映射的消费者。回退前先停止录制并确认写入完成，清空当前帧及版本相关缓存，再重载原模型和配置。无需迁移或覆写原始录制文件。

| 记录项 | 基线 | 候选版 |
| --- | --- | --- |
| 版本、平台、构建方式 | `df1163a`，Windows，已有 Release | 待填写 |
| 筛选回归 | 15/15 组通过 | 待执行 |
| 干净构建、完整回归和新增对照样本 | M0 补录 | 待执行 |
| 各设备回退、长时运行与性能报告 | M0 补录 | 待执行 |
| 已知差异、回退版本与交付结论 | 实施时记录 | 待签收 |
