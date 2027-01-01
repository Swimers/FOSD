# 变形重构回放功能技术与操作手册

本文档说明 `FOSD-ReArc` 统一变形重构回放模块（`src/replay/`）的架构设计、数据链路与日常操作步骤。原有仅适用于五梁预设的 `.replay.json` 回放流程已移除，并统一收敛至此模块。

---

## 一、技术架构

### 1.1 模块目录结构

遵循仓库 `src/` 目录规范（顶层门面 + 小写功能子目录）：

```
src/replay/
├── CMakeLists.txt
├── ReplayControl.h / .cpp           # 统一门面：加载/卸载、播放控制、Seek、倍速、循环
├── interfaces/
│   ├── ReplayTypes.h                # 数据结构、枚举与元类型声明
│   └── IReplayReader.h              # 读取器抽象接口
├── readers/
│   ├── ReplayReaderFactory.h / .cpp # 根据文件扩展名与 schema_id 自动探测分派
│   ├── CsvReplayReader.h / .cpp     # fosd.interrogator.v2 CSV 字节偏移索引读取器（O(1) Seek）
│   ├── SqliteReplayReader.h / .cpp  # fosd.interrogator.v2 SQLite 只读分页缓存读取器
│   └── ImuReplayReader.h / .cpp     # fosd.imu.v2 多地址 CSV/SQLite 合并时间轴 + ZOH 对齐
├── engine/
│   └── ReplayClock.h / .cpp         # 高精度播放时钟（QElapsedTimer + QTimer，倍速/循环）
└── dispatch/
    └── ReplayDispatcher.h / .cpp    # 按回放模式构造快照并分发至 CalculationControl
```

### 1.2 数据流与注入策略

回放**直接读取存储 v2 文件**，通过专用隔离接口注入 `CalculationControl`，绝不回灌 `communication/` 或 `protocol/`，也绝不进入 `storage/`：

```
fosd.interrogator.v2 (.csv / .sqlite / .db) ──► CsvReplayReader / SqliteReplayReader ─┐
                                                                                       ├──► ReplayControl ──► ReplayDispatcher
fosd.imu.v2 (*_0x*.csv / .sqlite / .db)     ──► ImuReplayReader (ZOH 零阶保持对齐)    ─┘           │
                                                                                                    ├──► submitReplayDofs()   (跳过标定与矩阵求解)
                                                                                                    ├──► submitReplayStrain() (跳过标定，重算自由度)
                                                                                                    ├──► submitReplayFrame()  (完整标定/求解链路)
                                                                                                    └──► imuSampleReplayed    (刷新 IMU 标记姿态)
```

- **存储严格隔离**：`CalculationWorker` 将实时链路与回放链路信号分离——只有实时 `processFrame()` 会触发 `liveCalibratedReady` / `liveResultReady`（直接连接至 `InterrogatorStorageWorker`）；回放调用仅触发 `calibratedReady` / `resultReady`，因此即使在底层单元测试中同时开启录制，回放帧也不会写入存储文件。
- **离线自由度与应变回放**：`NodeDof` 与 `Strain` 模式在 `CalculationWorker::resolveReplayAlgorithm()` 中按需构造轻量化插值/求解器实例（`HYY.IFE`、`FBG.Wing3`、`IMU.BSpline`、`IMU.Lagrange1m`、`IMU.Q81m`），无需预先连接设备或采集实时标定/参考帧即可完成离线回放。`YZX.Five.IFE` 仍依赖模型同名 JSON 配置文件。

### 1.3 读取器与索引设计

1. **CSV（`fosd.interrogator.v2`）**
   - 启动时单次顺序扫描构建 `m_rowOffsets`（`qint64` 字节偏移数组）与 `m_timestampsMs` 数组。
   - 随机跳转 `readFrameAt(index)` 直接 `seek()` 到行偏移，复杂度 O(1)。
   - 时间戳查询 `findIndexByTime(tsMs)` 使用 `std::lower_bound` 二分查找，复杂度 O(log N)。
   - 正确解析 `NaN` / `Inf` / `-Inf` 及引号转义字段。

2. **SQLite（`fosd.interrogator.v2`）**
   - 以 `QSQLITE_OPEN_READONLY` 只读模式打开，读取 `session_meta` 与 `interrogator_frames` 表结构。
   - 内置 256 行分页缓存（`LIMIT 256 OFFSET pageBase`），连续播放和局部拖拽无需逐帧查询。

3. **IMU 异步多流（`fosd.imu.v2`）**
   - **CSV**：选择任意 `<base>_0xXX.csv` 或基础名 `<base>.csv` 时，自动扫描同目录所有同前缀 `<base>_0x*.csv` 文件。
   - **SQLite**：自动枚举数据库内所有 `imu_0x*` 表。
   - 合并所有地址的时间戳生成升序全局时间轴 `m_timelineMs`。
   - **严格零阶保持（ZOH）**：对任意回放时刻 `playheadUtc`，通过 `std::upper_bound` 取每个地址 `receivedAtUtc <= playheadUtc` 的最新采样，不做 SLERP 插值。
   - 当某一地址在当前时刻之前尚无采样时，不输出该地址样本；仅当 8 个地址（`0x50`–`0x57`）均已有保持样本时，才组装完整 `core::FrameSnapshotPtr` 注入 `CalculationControl`，同时始终通过 `imuSampleReplayed` 更新已绑定显示点的立方体姿态。

### 1.4 注入路径选择优先级（`ReplayMode::Auto`）

| 优先级 | 条件 | 实际模式 | 性能与特点 |
| :--- | :--- | :--- | :--- |
| 1 | 文件包含 `dof_*` 且 `alg` 为空或与当前预设一致 | `NodeDof` | **最快**：跳过标定与方程求解，仅执行网格顶点插值 |
| 2 | 文件包含 `eps_*` | `Strain` | 跳过标定，重新求解节点自由度与位移（适用于标定不变的算法调试） |
| 3 | 文件包含 `wl_*` | `Wavelength` | 完整经过标定、应变计算、自由度求解与插值（适用于标定参数回归） |

### 1.5 回放与录制互斥

为避免回放帧与实测帧混写或线程资源争用，软件默认启用双向互斥：
- **回放激活期间**（状态为 `Playing` 或 `Paused`）：
  - `WorkbenchModel::setRecording(true, ...)`、`startStorage()`、`setImuRecording(true, ...)`、`startImuStorage()` 均返回 `false`，错误提示为“回放期间禁止开启存储录制”。
  - 解调仪界面 `pbtn_SaveDynamic` 与 IMU 界面 `pbtn_ImuSave` 同步禁用。
  - 点击回放面板“停止”或“关闭”释放互斥锁后，可立即恢复实时录制。
- **实时录制期间**（解调仪或 IMU 存储状态非 `Stopped`）：
  - 禁止打开或启动回放，错误提示为“请先停止存储录制后再启动回放”。
  - 回放面板“打开回放…”、“播放”、“上一帧”、“下一帧”及进度条同步禁用。

---

## 二、操作手册

### 2.1 支持的文件格式

| 数据源 | 扩展名 | Schema 标识 | 说明 |
| :--- | :--- | :--- | :--- |
| 解调仪 v2 | `.csv` | `# schema=fosd.interrogator.v2` | 单帧一行，需含 `ts_ms` 及至少一种 `wl_*` / `eps_*` / `dof_*` 列 |
| 解调仪 v2 | `.sqlite` / `.db` | `session_meta.schema_id = fosd.interrogator.v2` | 含 `session_meta` 与 `interrogator_frames` 表 |
| IMU v2 | `.csv` | `# schema=fosd.imu.v2` | 分地址存储，选择任一 `<base>_0xXX.csv` 自动加载同组文件 |
| IMU v2 | `.sqlite` / `.db` | `session_meta.schema_id = fosd.imu.v2` | 含 `session_meta` 与 `imu_0x*` 表 |

> [!NOTE]
> 旧版按通道分行存储的 33 列 CSV、旧版 `fosd_records` SQLite 表以及原五梁 `.replay.json` 文件不再支持。如需回放五梁数据，请使用解调仪采集页以 v2 格式重新录制。

### 2.2 界面控件说明

切换到三维可视化页面，打开左侧“回放”停靠面板（工具栏 `actionReplayDock`）：

1. **回放数据源**
   - **打开回放…**：选择 `.csv`、`.sqlite` 或 `.db` 文件。加载后显示文件名、类型、算法 ID、字段列表、总帧数和总时长，若当前已载入模型，将自动预览第 1 帧。
   - **关闭**：卸载当前回放文件并清空三维变形结果。
2. **回放配置**
   - **注入路径**：`自动（优先节点自由度）` / `节点自由度（快速）` / `应变（跳过标定）` / `波长（完整链路）`；IMU 数据源下固定使用 ZOH 对齐，此下拉框自动禁用。
   - **倍速**：支持 `0.25x`、`0.5x`、`1x`、`2x`、`4x`，播放中可实时切换且保持当前播放位置。
   - **循环播放**：开启后到达末帧自动从首帧继续播放；关闭后到达末帧自动停止在末帧并释放录制互斥锁。
3. **播放控制**
   - **进度条**：支持拖拽跳转到任意帧。
   - **上一帧 / 下一帧**：暂停播放并单帧步进。
   - **播放 / 暂停**：切换播放状态；主工具栏“开始 / 暂停 / 停止”按钮在回放激活期间会同步控制回放。
   - **停止**：停止播放、归位至第 1 帧并清空当前变形显示，保留已加载文件以便再次播放（同时释放存储录制锁定）。

### 2.3 典型使用流程

#### 场景 A：解调仪离线重构回放
1. 在顶部“解算方法”下拉框选择与录制数据匹配的预设（如 `HYY`、`YZX 五梁`），确保三维模型已载入。
2. 打开“回放”面板，点击“打开回放…”选择解调仪 v2 文件。
3. 默认保持“自动（优先节点自由度）”即可获得最高回放流畅度；如需验证新标定参数，可切换为“波长（完整链路）”（需先在解调仪页加载或配置标定参数）。
4. 点击“播放”或拖拽进度条查看任意时刻的三维变形场与关键点位移。

#### 场景 B：IMU 异步数据回放
1. 仅查看姿态时，在三维页把立方体标记绑定到记录中的 IMU 地址。若要重构位移，先选择与模型匹配的 IMU B 样条、Lagrange 或 Q8 方案，加载对应 STL，核对安装顺序。在结构处于基准状态且 8 路实时姿态齐全时采集 IMU 参考帧，确认参考已生效。
2. 在“回放”面板打开带四元数的 `*_0xXX.csv` 或 IMU SQLite 文件。系统自动发现同组地址，按零阶保持对齐姿态数据。
3. 点击“播放”。各地址有样本后，对应标记开始更新。位移重构还要求 `0x50`–`0x57` 都已有样本、模型匹配且参考帧有效。回放不会自动将首帧设为参考帧。

### 2.4 常见问题排查

- **提示“Unsupported or unrecognized CSV/SQLite replay schema”**：文件不是 `fosd.interrogator.v2` 或 `fosd.imu.v2` 格式；请检查文件头第一行 `# schema=...` 或 SQLite `session_meta` 表。
- **提示“Recorded algorithm '...' does not match active method '...'”**：当前选中的解算预设与文件录制的 `alg` 不一致。请切换到对应算法预设，或在文件包含应变/波长列时改选“应变”或“波长”注入路径。
- **打开文件后无法点击“开始保存”**：回放处于播放或暂停状态时默认禁止开启存储录制。点击“停止”或“关闭”退出回放即可恢复录制。
- **点击“打开回放…”或“播放”按钮置灰**：解调仪或 IMU 录制仍在进行中。请先停止对应页面的数据保存操作。
- **IMU 有姿态但无位移**。先确认已选 IMU 方案并载入匹配模型，再检查安装顺序和参考帧状态。没有有效参考帧时仅更新姿态标记。已有参考帧时，检查 8 个地址是否都有四元数样本。零阶保持不会向各地址的首帧之前外推。
