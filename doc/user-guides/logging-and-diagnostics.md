# FOSD 日志、崩溃转储与诊断模块技术与使用指南

本文档总结 `FOSD-ReArc` 日志与诊断模块（`fosd_logging`）的功能架构、实现方法、日志与崩溃转储查看分析方式，以及向软件各业务环节嵌入结构化日志的标准开发规范。

---

## 一、模块功能与架构总览

日志模块位于 [`src/logging/`](../../src/logging/)，以独立静态库 `fosd_logging` 构建（仅依赖 `Qt6::Core` 与动态加载的 Windows `DbgHelp.dll`，零重型第三方依赖），提供三大核心能力：

1. **统一结构化异步滚动日志**：通过 `qInstallMessageHandler` 全局接管 Qt 内部警告与业务分类日志，后台独立线程批量写盘，支持按日期 + 文件大小双维度滚动与自动清理。
2. **Windows 崩溃自动转储（MiniDump）**：捕获 SEH 异常、CRT 非法参数、纯虚函数调用及未捕获 C++ `std::terminate`，在崩溃瞬间以零堆分配、无 Qt 锁的方式写出 `.dmp`、`.crash.txt`、开机恢复标记 `last_crash.marker`，并触发活跃日志底层句柄紧急刷盘。
3. **自动脱敏与一键诊断包导出**：纯 C++/Qt 生成标准 ZIP 诊断包（含系统信息、脱敏日志、脱敏运行配置、可选崩溃转储与逐文件 SHA-256 清单），严格遵守[私有数据边界](../architecture/private-data-boundary.md)。

### 1.1 目录结构与职责划分

```text
src/logging/
├── CMakeLists.txt                       # 静态库 fosd_logging 构建定义
├── LoggingControl.h / .cpp              # 统一门面 + RAII SessionGuard + 并发快照管理
├── interfaces/
│   ├── LoggingTypes.h                   # LogLevel / LoggingSettings / 导出选项与结果结构
│   └── LogCategories.h / .cpp           # 9 个 QLoggingCategory 与高频限流宏
├── core/
│   ├── AsyncLogDispatcher.h / .cpp      # 有界队列 + 独立写盘线程 + 级别过滤 + 优先级保底
│   └── RotatingFileSink.h / .cpp        # 按日/按大小滚动 + 过期/超量清理 + 原生句柄刷盘
├── crash/
│   └── CrashHandlerWin.h / .cpp         # Windows 四类异常钩子 + MiniDumpWriteDump + 旧转储裁剪
└── diagnostics/
    ├── LogSanitizer.h / .cpp            # 路径/用户名/非回环IP/私有模型/标定数组脱敏引擎
    ├── SystemInfoCollector.h / .cpp     # OS/CPU/Qt版本/BUILD-INFO.json 运行环境采集
    └── DiagnosticBundler.h / .cpp       # 纯 C++ Store ZIP 打包器（CRC-32 + 中央目录 + EOCD + SHA-256）
```

### 1.2 整体数据流

```mermaid
flowchart LR
    Biz["业务代码 qCInfo / FOSD_LOG_*_THROTTLED"] --> Handler["LoggingControl::handler<br/>(thread_local 重入保护)"]
    Qt["Qt/VTK/SQLite 内部警告"] --> Handler
    Handler -->|"shared_ptr 快照"| Disp["AsyncLogDispatcher<br/>(有界队列 4096 + 独立写盘线程)"]
    Disp -->|"批量 64 条/500ms<br/>Warning+ 立即刷盘"| Sink["RotatingFileSink<br/>(按日/大小滚动 + 清理)"]
    Sink --> LogFile["logs/fosd-YYYYMMDD.log"]
    Crash["CrashHandlerWin<br/>(无堆分配/无 Qt 锁)"] -->|"FlushFileBuffers"| Sink
    Crash --> Dump["CrashDumps/*.dmp<br/>*.crash.txt + last_crash.marker"]
    LogFile --> Bundler["DiagnosticBundler + LogSanitizer"]
    Dump --> Bundler
    Ini["config/parameters.ini"] --> Bundler
    Bundler --> Zip["FOSD-Diagnostics-*.zip"]
```

---

## 二、核心实现方法详解

### 2.1 异步写盘、背压与线程安全

- **双重并发保护（[`LoggingControl.cpp`](../../src/logging/LoggingControl.cpp)）**：
  - 使用 `m_lifecycleMutex` 串行化初始化/切换/关闭，使用 `m_controlMutex` 保护 `std::shared_ptr<AsyncLogDispatcher>` 快照读取，避免在「设置」中动态修改日志级别（`applySettings`）时与高频业务线程发生 UAF 竞态。
  - 在 `handler()` 内使用 `static thread_local bool s_inHandler` + `QScopedValueRollback` 防止日志系统自身产生递归重入死锁。
  - 初始化时保存 `qInstallMessageHandler` 返回的旧处理器 `m_previousHandler`，退出 `shutdown()` 时完整还原。
- **有界队列与分级背压（[`AsyncLogDispatcher.cpp`](../../src/logging/core/AsyncLogDispatcher.cpp)）**：
  - 普通队列容量上限默认 `4096`（`m_capacity`），由独立 `std::thread` 后台消费写盘。
  - **批量与实时平衡**：普通日志每累计 64 条或间隔 500 ms 批量 `flush()`；一旦出现 `Warning` / `Critical` / `Fatal`，进入高优先级队列 `m_priority` 优先消费并立即 `flush()`。
  - **过载保底**：队列满时仅丢弃 `Debug` / `Info` 并累计原子计数器 `m_dropped`，**绝不丢弃 `Warning` / `Critical` / `Fatal`**。

### 2.2 双维度日志滚动与原生句柄刷盘

实现位于 [`RotatingFileSink.cpp`](../../src/logging/core/RotatingFileSink.cpp)：

- **目录解析顺序**：`LoggingSettings::directory` → 环境变量 `FOSD_LOG_DIR` → `<AppDir>/logs` → 不可写时回退 `<GenericDataLocation>/FOSD/logs`。
- **滚动策略**：当日活跃文件为 `fosd-YYYYMMDD.log`；跨日（午夜）自动切换新日期文件并刷新原生句柄；同日文件体积达到 `maxFileSizeMb`（默认 10 MB）时按 `fosd-YYYYMMDD.1.log`、`fosd-YYYYMMDD.2.log` 顺序滚动。
- **自动清理（`prune()`）**：优先依据文件名日期前缀（回退 `lastModified`）删除超出 `retentionDays`（默认 14 天）的历史文件，再按修改时间保留最新的 `maxFiles`（默认 10 个）。
- **崩溃应急刷盘**：每次打开/滚动日志文件后，将 Win32 原生句柄 `_get_osfhandle(m_file.handle())` 写入无锁原子变量 `m_native`；崩溃时经无锁 `activeDispatcher` / `emergencyReaders` 直接调用 `FlushFileBuffers`，不碰任何 Qt 互斥锁。

### 2.3 Windows 崩溃捕获（Crash-Safe 设计）

实现位于 [`CrashHandlerWin.cpp`](../../src/logging/crash/CrashHandlerWin.cpp)：

- **初始化阶段预备**：预检可写目录（`FOSD_CRASH_DUMP_DIR` → `<AppDir>/CrashDumps` → `<GenericDataLocation>/FOSD/CrashDumps`）、按 `maxCrashDumps`（默认 5）裁剪旧 `.dmp` 与伴随 `.crash.txt`、预加载 `DbgHelp.dll` 解析 `MiniDumpWriteDump`、将路径与版本号拷入静态 `wchar_t` 缓冲，并调用 `SetThreadStackGuarantee(32 KB)` 预留栈溢出处理空间。
- **四类异常全覆盖**：`SetUnhandledExceptionFilter`、`_set_invalid_parameter_handler`、`_set_purecall_handler`、`std::set_terminate`（后三类通过 `RtlCaptureContext` 构造栈上 `EXCEPTION_POINTERS` 写出真实 `MDMP` 后 `_exit(3)`）。
- **零堆分配与单线程互斥**：通过无锁原子状态机 `FilterState`（`Disabled` / `Ready` / `Writing`）防止并发重入单线程 `DbgHelp`，回调内仅使用栈缓冲 + `swprintf_s` + `CreateFileW` / `MiniDumpWriteDump` / `WriteFile`，零 `new`/`QString`。
- **默认转储类型**：`MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpScanMemory`；设置环境变量 `FOSD_FULL_DUMP=1` 可切换全内存转储。

### 2.4 自动脱敏与纯 C++ 诊断包打包

- **脱敏引擎（[`LogSanitizer.cpp`](../../src/logging/diagnostics/LogSanitizer.cpp)）**：
  - **文本脱敏**：`%USERPROFILE%` 及任意 `X:\Users\<含中文用户名>` → `<USERPROFILE>`；`<APP_DIR>`、`<MODEL_ROOT>` 符号化；其余绝对路径 → `<REDACTED_PATH>/<文件名>`；非回环 IPv4（保留 `127.0.0.1` 与 `0.0.0.0`）→ `<REDACTED_IP>`。
  - **INI 脱敏**：`[storage.*]` 下的 `path` → `<REDACTED_PATH>`；`[calculation.models]` 下仅保留 4 个随包默认模型（`LeftWing2_new.stl`、`imu_flat_reference_800x400mm.stl`、`imu_membrane_1000x1000mm.stl`、`YZX5.stl`），其余私有模型路径脱敏；`originalWavelength`、`calibrationFactors`、`calibrationOffsets` 替换为 `<REDACTED_ARRAY:len=N>`（保留 `@Invalid()` 不误改）。
- **诊断打包（[`DiagnosticBundler.cpp`](../../src/logging/diagnostics/DiagnosticBundler.cpp)）**：
  - 纯 C++ 实现标准 Store ZIP（本地文件头 + IEEE CRC-32 + UTF-8 标志 `0x0800` + 中央目录 + EOCD），无需调用外部压缩程序，Windows 资源管理器与 PowerShell `Expand-Archive` 均可直接解压。
  - 打包内容：`system-info.json`、按 `maxLogDays`（默认 3 天）与 `maxLogBytes`（默认 20 MB）筛选后的脱敏 `logs/*.log`、`config/parameters.sanitized.ini`、可选 `crashes/*.dmp` 与脱敏 `*.crash.txt`，以及包含文件清单、逐文件 SHA-256 与脱敏统计计数的 `diagnostics-manifest.json`。
  - 严格排除 `data/Model/*` 及任何 `.stl`/`.csv`/`.sqlite`/`.db` 实测或模型文件。

### 2.5 配置持久化、界面与安装器协同

- **配置节 `[logging]`（[`src/config/core-defaults.ini`](../../src/config/core-defaults.ini)）**：

```ini
[logging]
enabled=true
minLevel=1
maxFileSizeMb=10
maxFiles=10
retentionDays=14
enableCrashDump=true
maxCrashDumps=5
categoryRules=
```

- **启动与崩溃恢复（[`apps/FOSD-Classic-QWidgets/main.cpp`](../../apps/FOSD-Classic-QWidgets/main.cpp)）**：在设置 `ApplicationVersion` 后从 `ParameterStore` 加载 `[logging]` 配置并以 RAII `SessionGuard` 启动日志；主窗口显示后异步检查 `last_crash.marker`，若上次发生崩溃则提示用户一键导出诊断包并清除标记。
- **UI 设置页（[`SoftwareSettingsDialog.cpp`](../../ui/FOSD-Classic-QWidgets/features/update/SoftwareSettingsDialog.cpp)）**：软件设置新增 **「日志与诊断」** 页，支持在线调整开关、级别、保留天数、崩溃转储开关，以及「打开日志目录」和「一键导出诊断包…」。
- **打包与卸载隔离**：[`Updater/Pack-Release.ps1`](../../Updater/Pack-Release.ps1) 自动排除 `logs/`、`CrashDumps/`、`.log`、`.dmp`；[`Installer/FOSD-Classic-QWidgets.iss`](../../Installer/FOSD-Classic-QWidgets.iss) 在卸载勾选清除用户数据时一并清理 `{app}\logs` 与 `{app}\CrashDumps`。

---

## 三、如何查看与分析输出日志

### 3.1 文件位置与快速定位

- **软件内直达**：点击主界面左下角「软件设置」→「日志与诊断」→ **「打开日志目录」**。
- **默认磁盘路径**：
  - 便携解压版 / 安装版（默认 `%LocalAppData%\Programs\FOSD`）：
    - 日志：`<安装目录>\logs\fosd-YYYYMMDD.log`（及 `.1.log`、`.2.log`）
    - 崩溃转储：`<安装目录>\CrashDumps\FOSD-<版本>-YYYYMMDD-HHMMSS-pid<PID>-tid<TID>.dmp` 与同名 `.crash.txt`
  - 若安装目录只读，自动回退至 `%LocalAppData%\FOSD\logs\` 与 `%LocalAppData%\FOSD\CrashDumps\`。
  - 调试/测试时可通过环境变量覆盖：`FOSD_LOG_DIR`、`FOSD_CRASH_DUMP_DIR`、`FOSD_FULL_DUMP=1`。

### 3.2 单行日志格式解析

每条日志为 UTF-8 单行结构化格式：

```text
2026-12-28T09:12:34.567+08:00 [WARNING] [tid:14820] [fosd.comm] Serial port read timeout (suppressed 42 similar messages) (Serialport.cpp:118)
```

| 字段 | 含义 | 排查用途 |
| --- | --- | --- |
| `2026-12-28T09:12:34.567+08:00` | 毫秒级 ISO-8601 本地时间戳 | 定位卡顿耗时、与实测数据时间戳对齐 |
| `[WARNING]` | 级别：`DEBUG` / `INFO` / `WARNING` / `CRITICAL` / `FATAL` | 快速筛选异常与错误 |
| `[tid:14820]` | 线程 ID | 区分 GUI 主线程、通信线程、解算线程、存储线程，排查跨线程竞态或阻塞 |
| `[fosd.comm]` | 业务模块分类（`QLoggingCategory`） | 按子系统精准过滤，忽略无关噪声 |
| 正文与 `(suppressed N ...)` | 业务事件描述 + 限流期间被折叠的重复次数 | 识别高频抖动或断连风暴 |
| `(Serialport.cpp:118)` | 源码文件名与行号（Release 若无上下文则省略） | 直接定位源码行 |

### 3.3 常用 PowerShell 日志分析命令

```powershell
# 1. 实时跟踪当日最新日志（类似 Linux tail -f）
Get-Content ".\logs\fosd-$(Get-Date -Format yyyyMMdd).log" -Wait -Tail 50 -Encoding UTF8

# 2. 只看所有 WARNING / CRITICAL / FATAL 异常
Select-String -Path ".\logs\fosd-*.log" -Pattern "\[(WARNING|CRITICAL|FATAL)\]"

# 3. 按业务模块筛选（例如仅排查解算与回放链路）
Select-String -Path ".\logs\fosd-*.log" -Pattern "\[(fosd\.calc|fosd\.replay)\]"

# 4. 追踪单个线程的完整执行轨迹（排查死锁/卡死）
Select-String -Path ".\logs\fosd-20261228.log" -Pattern "\[tid:14820\]"

# 5. 统计各模块告警分布，快速定位故障热点
Select-String -Path ".\logs\fosd-*.log" -Pattern "\[WARNING\]|\[CRITICAL\]" |
  ForEach-Object { if ($_.Line -match '\[(fosd\.[a-z]+)\]') { $Matches[1] } } |
  Group-Object | Sort-Object Count -Descending
```

### 3.4 按需精细开启模块调试日志（`categoryRules`）

在 `config/parameters.ini` 的 `[logging]` 节中，将 `minLevel=0`（或在设置界面选 `Debug`），并通过 `categoryRules` 精准放行单个模块，避免全量开启 `Debug` 产生过多噪声：

```ini
[logging]
minLevel=0
# 关闭全局 debug，仅开启通信与解算模块的 debug 日志
categoryRules=fosd.*.debug=false\nfosd.comm.debug=true\nfosd.calc.debug=true
```

### 3.5 分析崩溃转储（`.crash.txt` + `.dmp`）与诊断包

1. **先看 `.crash.txt`**：直接读取异常码（如 `0xC0000005` 表示空指针/越界访问冲突，`0xE0000001` 表示 `std::terminate` / CRT 异常）、崩溃地址、软件版本与 UTC 时间。
2. **结合崩溃前日志**：在对应日期的 `fosd-YYYYMMDD.log` 中定位崩溃时间点前最后 20 行（崩溃回调已触发 `FlushFileBuffers` 尽力落盘），还原用户崩溃前的操作步骤。
3. **符号化堆栈分析（`.dmp`）**：
   - 使用 **Visual Studio** 或 **WinDbg** 直接打开 `.dmp` 文件；
   - 加载对应构建版本的 `.pdb` 符号表（建议每次发布 Release 时在内部归档 `FOSD-Classic-Application.pdb`），执行 `!analyze -v`（WinDbg）或点击“使用仅限本机进行调试”（VS），即可直接定位到崩溃函数调用栈与局部变量。
4. **远程排障**：让现场用户通过「设置 → 日志与诊断 → 一键导出诊断包…」发送 `.zip`，解压后核对 `diagnostics-manifest.json` 确认完整性与脱敏计数，再结合 `system-info.json`（OS/Qt/版本）、`config/parameters.sanitized.ini`、`logs/` 与 `crashes/` 复现定位。

---

## 四、日志输出如何嵌入当前软件的各个环节

### 4.1 当前已接入状态

- **全局兜底已生效**：由于 `LoggingControl` 在 [`main.cpp`](../../apps/FOSD-Classic-QWidgets/main.cpp) 通过 `qInstallMessageHandler` 全局接管，软件中所有已有的 `qDebug`/`qInfo`/`qWarning`/`qCritical` 以及 Qt/VTK/SQLite 底层警告均已自动落盘。
- **已接入的显式分类埋点**：
  - [`apps/FOSD-Classic-QWidgets/main.cpp`](../../apps/FOSD-Classic-QWidgets/main.cpp)：`qCInfo(fosdApp)` 记录应用启动。
  - [`ui/FOSD-Classic-QWidgets/model/WorkbenchModel.cpp`](../../ui/FOSD-Classic-QWidgets/model/WorkbenchModel.cpp)：`qCInfo(fosdStorage)` 记录解调仪与 IMU 存储会话启停，`qCInfo(fosdReplay)` 记录回放停止。

### 4.2 在业务模块中接入日志的标准方式

**步骤 1：在目标子模块的 `CMakeLists.txt` 中链接 `fosd_logging`**

```cmake
target_link_libraries(fosd_<module> PRIVATE fosd_logging)
```

> 注：`fosd_classic_model`、`fosd_classic_widgets` 与 `apps/FOSD-Classic-QWidgets` 已链接 `fosd_logging`，UI 与工作台层可直接包含头文件使用。

**步骤 2：包含头文件并按职责选用对应 `QLoggingCategory`**

```cpp
#include "logging/interfaces/LogCategories.h"
```

| 分类标识 | 宏名 | 适用模块与建议埋点事件 |
| --- | --- | --- |
| `fosd.app` | `fosdApp` | 应用启动/退出、配置初始化/失败、高 DPI 缩放检测、未处理异常恢复提示 |
| `fosd.comm` | `fosdComm` | 串口/TCP/UDP 打开、关闭、绑定端口、断连重连、读写错误（错误建议限流） |
| `fosd.protocol` | `fosdProtocol` | 协议切换、帧头/CRC 校验失败（**必须限流**）、IMU 轮询超时/地址无响应 |
| `fosd.calc` | `fosdCalc` | 解算方法切换、标定参数生效/置零完成、模型绑定/顶点数、矩阵奇异/求解失败（**必须限流**） |
| `fosd.storage` | `fosdStorage` | 存储会话启动/停止、文件切分/关闭、SQLite 事务失败、磁盘空间不足告警 |
| `fosd.replay` | `fosdReplay` | 回放文件打开（schema/总帧数/模式）、播放/暂停/跳转异常、与录制互斥拦截 |
| `fosd.vis` | `fosdVis` | STL 模型加载（顶点数/面片数/耗时）、OpenGL 上下文信息、着色模式切换、VTK 渲染报错 |
| `fosd.ui` | `fosdUi` | 主题切换、关键弹窗操作、设置保存失败、工作台状态切换 |
| `fosd.updater` | `fosdUpdater` | 清单拉取结果、版本比对、校验失败、更新进程拉起 |

### 4.3 低频生命周期埋点 vs 高频热路径限流范式

- **低频状态变迁（直接记录）**：连接启停、算法切换、模型加载、标定置零、存储/回放会话控制等每秒不足数次的事件：

```cpp
qCInfo(fosdCalc) << "Switched reconstruction method to" << methodId
                 << "modelPoints=" << pointCount;

if (!openSuccess) {
    qCWarning(fosdComm) << "Failed to open transport:" << transportName
                        << "error=" << errorString;
}
```

- **高频热路径（严禁无条件打印，必须使用限流宏）**：UDP/串口收包循环、帧解析、实时解算、VTK 渲染循环等 20~1000 Hz 路径中，正常成功帧**不要打 `Info`**（必要时用 `qCDebug`），异常分支使用 [`LogCategories.h`](../../src/logging/interfaces/LogCategories.h) 提供的限流宏：

```cpp
// 同类异常每 1000 ms 最多输出 1 条，并自动附加 "(suppressed N similar messages)"
FOSD_LOG_WARN_THROTTLED(fosdProtocol, 1000,
    QStringLiteral("Invalid CRC packet dropped, bytes=%1").arg(packet.size()));

FOSD_LOG_ERROR_THROTTLED(fosdCalc, 2000,
    QStringLiteral("IFE solver returned non-finite displacement"));
```

### 4.4 嵌入日志的工程红线

1. **禁止在热循环中拼接大字符串**：在 `FOSD_LOG_*_THROTTLED` 中，消息表达式仅在超过 `intervalMs` 真正输出时才会求值；普通高频调试日志请使用 `qCDebug(cat)`（当 `minLevel > Debug` 或规则关闭时可直接短路），避免每帧构造 `QString`。
2. **禁止记录原始私有工程数据**：日志中只记录**统计摘要与结构元数据**（如通道数、帧序号、顶点数、耗时 ms、错误码），**不要**把完整 30 路零载波长数组、标定系数矩阵或实测原始波形打印进日志；路径类信息虽会在导出诊断包时被 `LogSanitizer` 脱敏，但本地日志也应尽量使用相对路径或文件名。
3. **级别使用规范**：
   - `Debug`：高频诊断细节、状态机内部追踪（默认关闭）；
   - `Info`：关键业务里程碑（启停、切换、加载完成，默认开启）；
   - `Warning`：可恢复异常（单次丢包、校验失败、用户操作被互斥拦截、配置回退）；
   - `Critical`：功能不可用级错误（端口无法打开、SQLite 写入中断、模型加载失败、更新校验不通过）；
   - `Fatal`：不可恢复错误（会触发立即刷盘并中止进程）。

---

## 五、相关测试与验证入口

- **核心单元测试（`fast`）**：[`test/logging_tests.cpp`](../../test/logging_tests.cpp)（覆盖格式/级别/分类过滤、旧 handler 还原、按日/按大小滚动与过期清理、8 线程并发与背压保底、限流宏、脱敏精度与诊断 ZIP 解压 + SHA-256 逐项校验）。
- **跨进程崩溃转储集成测试（`integration`）**：[`test/crash_dump_tests.cpp`](../../test/crash_dump_tests.cpp) + [`test/crash_probe.cpp`](../../test/crash_probe.cpp)（覆盖 `access_violation`、`terminate` 真实生成 `MDMP` 魔数 `.dmp`、`.crash.txt`、`last_crash.marker` 与 `maxCrashDumps` 裁剪）。
- **UI 设置与导出测试**：[`ui/FOSD-Classic-QWidgets/tests/update_features_tests.cpp`](../../ui/FOSD-Classic-QWidgets/tests/update_features_tests.cpp)（`softwareSettingsLoggingPage`）。
- **打包隔离测试**：[`Updater/tests/Run-Tests.ps1`](../../Updater/tests/Run-Tests.ps1)（确认发行 ZIP 严格排除 `logs/`、`CrashDumps/`、`.log`、`.dmp`）。
