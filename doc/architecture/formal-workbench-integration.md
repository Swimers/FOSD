# FOSD-Classic-QWidgets 业务闭环对接

> 2026-11-08：Classic 已迁移为三层 MVP；旧 Backend 请求转发链已删除，当前边界与测试命名见 [MVP 迁移指南](classic-mvp-ui-backend-connection.md)。

Classic 工作台由 `ui/FOSD-Classic-QWidgets/application` 装配。应用入口位于 `apps/FOSD-Classic-QWidgets`，使用 `fosd-widgets` 预设构建后运行 `build/fosd-widgets/deploy/Release/FOSD-Classic-QWidgets.exe`。

## 架构与线程

```text
View → FormBinding → Presenter → WorkbenchModel
                                  ├─ ProtocolControl
                                  │   └─ 通信与协议解析，发布波长及 IMU 快照
                                  ├─ CalculationControl
                                  │   ├─ CalculationWorker → CalculationRepository
                                  │   ├─ InterrogatorStorageWorker
                                  │   └─ ImuStorageWorker
                                  └─ VisualizationControl → GUI 线程更新 VTK 场景
```

Presenter 处理交互请求、文件选择和控件更新。WorkbenchModel 调用后端控制器，维护模型版本、配置确认及两类录制状态。成功提交异步请求后，界面通过 `stateChanged` 刷新最终状态，通过 `messageChanged` 显示提示。同一条连续提示只发送一次。

解算线程每 10 ms 读取最新快照，可能跳过中间帧。工作台把 `frameParsed` 和 `imuSampleReady` 分别接至解调仪与 IMU 录制入口。实时应变及节点自由度在解算线程中直接交给解调仪存储 Worker。两类录制分别配置、启停和上报进度，回放期间禁止录制。详见[存储接入](storage-integration.md)。

## 控件对接范围

| 界面 | 已连接业务 |
| --- | --- |
| 通信 | 串口枚举、串口开关、UDP 绑定、TCP 客户端、手动发送、接收显示/清空、通道状态与诊断 |
| 波长与标定 | 按 FBG 方案配置 12、3 或 30 路输入，源序号从 1 开始，后端从 0 开始。先进行波长倍率与 nm 偏置校正，再计算应变。 |
| 保存 | 解调仪按帧保存选定的数据源、波长、应变和节点自由度。IMU 按地址保存样本。两个采集页独立设置 CSV 或 SQLite 及输出路径。 |
| 二维观察页 | 开始/暂停刷新模型的原始坐标、物理位移及变形坐标表；标定配置窗口。没有用波长数据伪造光谱或二维形状图 |
| 三维模型 | STL 载入与清除；提交到解算并等待 `modelAccepted`，按模型版本接结果；点数、三角面数、关键点数及最大物理位移 |
| 色图 | X/Y/Z/总位移，归一化/物理值、符号/绝对值、自动/手动色标、刷新率及显示倍率。手动范围在物理值模式下可编辑 |
| 关键点 | 全选、清空、ID 查找/选中、逐点加入/批量删除、原始位置/位移表、标记渲染；左键选点与位置随模型更新 |
| 场景 | 坐标轴及尺寸、三平面网格及尺寸、鼠标相机锁定、六个标准视角 |
| 硬件数据 | 从 `CalculationControl::calibratedReady` 读取 IFE 输入源序号和标定应变，不依赖三维模型已载入 |

实时显示的暂停和停止只控制画面更新，通信、解算和存储可继续运行。文件回放使用单独的 `PlaybackState`。单步时可刷新网格，同时保持播放器暂停。预览模式下选点显示原始坐标，变形位置显示占位符。通道筛选只影响曲线显示。

## 变形重构与录制验证

1. 在三维页选择匹配的算法与模型，等待模型确认。FBG 需要匹配的波长基准。IMU 从姿态重建位移时需要有效参考帧。
2. 使用解调仪时核对数据源和传感器顺序。在解调仪页选择波长、应变或自由度帧，开始解算并录制。五梁实时联调见 [YZX 模拟工具](../../tools/yzx/README.md)。
3. 在 IMU 页独立配置保存路径，勾选四元数以便回放。保存时核对两套会话各自的进度和错误信息。
4. 停止录制后，在统一回放面板打开文件。对照[回放指南](../user-guides/deformation-replay.md)检查播放、暂停、单步及姿态标记。

## 测试

```powershell
# 需要匹配的 Release VTK DLL 和可创建 OpenGL 上下文的桌面
cmake --preset fosd-widgets
cmake --build --preset fosd-widgets-full-release
ctest --preset fosd-widgets-release
```

`test_workbench_main` 检查工作台交互、录制互斥、IMU 参考提示与五梁状态。五梁随包模型用例需设置 `FOSD_BUNDLE_ROOT`。`test_storage`、`test_replay` 和 `test_end_to_end` 检查文件布局、回放读取与数据传递。

上述测试不替代真实串口/设备验收；基础 UDP/TCP 拆包与各协议仍由原有模块测试覆盖。Debug 需另配与 Debug 库匹配的运行 DLL。
