# FOSD 光纤传感解调仪上位机

FOSD（Fiber Optic Sensing Demodulator）是面向光纤光栅（FBG）解调、IMU 姿态采集、结构变形解算与三维可视化的 Windows/C++ 桌面软件。项目采用分层 CMake 架构，以 **FOSD-Classic-QWidgets** 作为主要工作台入口，支持多协议实时采集、变形重构、数据存储、统一回放与 VTK 三维显示。

- **技术栈**：C++17 · Qt 6.11.2 · VTK 9.7.3 · CMake Presets（Windows x64 / MSVC v145）
- **版本**：3.6.8（见 [`CMakeLists.txt`](CMakeLists.txt)）
- **许可证**：[GNU GPL v3 或更新版本（GPL-3.0-or-later）](LICENSE)

真实模型、点阵、标定与采集数据不随公开源码分发，仓库 `data/` 目录仅保留 QSS 主题样式及其许可证；边界说明见[私有数据说明](doc/architecture/private-data-boundary.md)。

## 核心功能

| 模块 | 功能概览 |
| --- | --- |
| 通信与协议 | 支持 UDP、TCP 与串口传输；解析 MP、JCS 与串口波长协议，并提供独立 IMU 串口 Modbus RTU 采集与姿态滤波 |
| 标定与解算 | 支持波长与应变标定、通道重排与置零；提供 HYY IFE、Wing3 FBG、YZX 五梁等 FBG 解算及 IMU B 样条、Lagrange、Q8 变形重构 |
| 三维可视化 | 基于 VTK 提供 STL 模型加载、实时网格变形、位移着色、场景环境、相机控制与关键点拾取显示 |
| 数据存储 | 解调仪与 IMU 独立会话管理，支持 CSV / SQLite 写入 |
| 统一回放 | 支持解调仪与 IMU 录制数据的加载、播放、暂停、停止、单步、跳转、倍速与循环回放 |
| 参数配置 | 分区 INI 管理，区分默认模板与用户运行配置，支持 `FOSD_CONFIG_FILE` 覆盖 |
| 工作台界面 | Classic 三层 MVP 界面，集成连接、硬件数据、IMU、模型、三维显示、回放与深浅主题 |
| 配套工具 | 提供独立 QML / QWidgets 通信助手、协议模拟器、源码格式化脚本、公开数据检查脚本及 Windows 自动更新组件 |

## 应用入口

| 目标 | 预设 | 说明 |
| --- | --- | --- |
| `FOSD-Classic-QWidgets` | `fosd-widgets` | 主业务工作台，集成完整采集、解算、存储、回放与三维显示能力 |
| `communication-assistant-QML` | `communication-assistant-QML` | 独立 QML 通信助手 |
| `CommunicationAssistantWidgets` | `communication-assistant-widgets` | 独立 QWidgets 通信助手 |

此外，工程在 `tools/` 中提供 `MPWavelengthSimulator`、`SerialWavelengthSimulator`、`Wing3FbgSimulator` 等模拟器目标，用于协议与链路调试。

## 架构概览

Classic 工作台采用 **View → Presenter → WorkbenchModel** 的三层 MVP 结构，底层业务以独立静态库组织。通信、协议、解算与存储工作于后台线程，通过只读快照和仓储与 GUI 线程解耦；回放数据直接注入解算层，与实时采集及录制相互隔离。

```mermaid
flowchart LR
    Device[解调仪 / 模拟器] --> Comm[通信与协议解析]
    IMU[IMU 传感器] --> Comm
    Comm --> Repo[只读帧快照仓储]
    Repo --> Calc[标定与变形解算]
    Calc --> Result[解算结果仓储]
    Repo --> Store[CSV / SQLite 存储]
    Calc --> Store
    Result --> VTK[VTK 三维可视化]
    Store --> Replay[统一回放]
    Replay --> Calc
```

## 目录结构

```text
FOSD-ReArc/
├── apps/                        # 应用启动器、部署脚本与可执行文件目标
├── ui/
│   ├── FOSD-Classic-QWidgets/   # 主工作台 MVP 界面与资源
│   ├── communication-assistant-QML/
│   └── CommunicationAssistantWidgets/
├── src/
│   ├── communication/           # UDP / TCP / 串口传输与解码
│   ├── protocol/                # 协议解析、IMU 轮询与帧发布
│   ├── core/                    # 只读帧、数据模型与仓储
│   ├── config/                  # 参数定义、INI 编解码与存储
│   ├── calculation/             # 标定、FBG / IMU 解算与控制
│   ├── storage/                 # CSV / SQLite 数据记录
│   ├── replay/                  # 统一回放读取、时钟与调度
│   ├── visualization/           # VTK 网格、形变、着色与交互
│   └── logging/                 # 预留日志模块
├── test/                        # 单元测试、集成测试与可视化测试
├── tools/                       # 模拟器、格式化与公开数据检查脚本
├── Installer/                   # Windows 安装器脚本与打包工具（Inno Setup）
├── Updater/                     # Windows 更新客户端与发布脚本
├── Release/                     # 发行说明与打包说明
├── doc/                         # 架构文档、用户指南与参考资料
├── data/QSS/                    # 公开 QSS 主题样式及许可证
├── lib/VTK/                     # VTK 9.7.3 Qt6 Windows x64 SDK
├── cmake/                       # 平台与 CMake 辅助模块
├── CMakeLists.txt
├── CMakePresets.json
└── LICENSE
```

## 快速构建与运行

### 环境要求

- **操作系统**：Windows x64（图形界面与可视化测试需要可用 OpenGL 环境）
- **编译器**：Visual Studio 2026（MSVC `v145` x64 工具集）
- **CMake**：3.20 及以上
- **Qt**：6.11.2 `msvc2022_64`
- **VTK**：9.7.3 Qt6 Windows x64 SDK（默认使用仓库 `lib/VTK/VTK-9.7.3-Qt6-Win-x64`）

### 常用预设

| 预设 | 用途 |
| --- | --- |
| `fosd-widgets` | 配置 Classic 主工作台及相关测试 |
| `fosd-core` | 仅配置核心库与测试（无工作台界面） |
| `communication-assistant-QML` | 配置独立 QML 通信助手 |
| `communication-assistant-widgets` | 配置独立 QWidgets 通信助手 |
| `fosd-widgets-debug` / `fosd-widgets-release` | 构建并部署 Classic 主工作台 |
| `fosd-widgets-full-debug` / `fosd-widgets-full-release` | 构建配置中的全部目标 |
| `fosd-widgets-fast-release` | 构建快速测试目标 `fosd_fast_tests` |
| `fosd-core-release` | 构建核心快速测试 |

### 配置、构建与测试

在仓库根目录执行（请将示例路径替换为本机实际安装路径）：

```powershell
cmake --list-presets=all

cmake --preset fosd-widgets `
  -DFOSD_QT_ROOT="C:/Qt/6.11.2/msvc2022_64" `
  -DFOSD_VISUALIZATION_VTK_ROOT="$PWD/lib/VTK/VTK-9.7.3-Qt6-Win-x64"

cmake --build --preset fosd-widgets-release
```

运行测试：

```powershell
# 快速测试
cmake --build --preset fosd-widgets-fast-release
ctest --preset fosd-widgets-fast-release

# 完整回归
cmake --build --preset fosd-widgets-full-release
ctest --preset fosd-widgets-release

# 仅核心模块
cmake --preset fosd-core
cmake --build --preset fosd-core-release
ctest --preset fosd-core-release
```

部署并启动 Release 版本：

```powershell
cmake --build build/fosd-widgets --config Release --target fosd_classic_deploy
& .\build\fosd-widgets\deploy\Release\FOSD-Classic-QWidgets.exe
```

在 Visual Studio 或 VS Code 中打开仓库根目录后，直接选择 `CMakePresets.json` 中的 `fosd-widgets` 或 `fosd-core` 预设即可完成配置与调试。

## 配置与数据边界

- `src/config/core-defaults.ini` 为默认参数模板，部署后位于应用目录 `config/core-defaults.ini`；用户修改写入 `config/parameters.ini`，可通过环境变量 `FOSD_CONFIG_FILE` 指定独立配置文件。
- `FOSD_MODEL_ROOT` 可用于指定本地模型根目录。工程模型与采集数据不纳入 Git 跟踪，提交前请运行检查：

```powershell
py tools/check-public-data.py
git ls-files data
```

## 相关文档

| 文档 | 内容 |
| --- | --- |
| [文档总索引](doc/README.md) | 架构、指南与参考资料总览 |
| [Classic 界面说明](ui/FOSD-Classic-QWidgets/README.md) | 主工作台目录结构与 MVP 分工 |
| [架构总览](doc/architecture/README.md) | 模块职责与集成说明 |
| [变形重构回放说明](doc/user-guides/deformation-replay.md) | 统一回放使用手册 |
| [用户指南目录](doc/user-guides/README.md) | 操作流程与使用指南 |
| [构建预设说明](doc/user-guides/build-presets.md) | 构建预设与调试说明 |
| [模拟器工具](tools/mp-wavelength-simulator/README.md) | [MP](tools/mp-wavelength-simulator/README.md) · [串口](tools/serial-wavelength-simulator/README.md) · [Wing3](tools/wing3-fbg-simulator/README.md) · [YZX](tools/yzx/README.md) |
| [Windows 安装器](Installer/README.md) | Inno Setup 6 离线安装包脚本与构建说明 |
| [Windows 更新组件](Updater/README.md) | 更新客户端、打包与发布脚本 |
| [发行说明](Release/README.md) | 发行包与打包流程 |
| [私有数据边界](doc/architecture/private-data-boundary.md) | 公开源码与工程数据隔离说明 |

## 参与开发

修改代码前请查阅对应模块文档，保持界面、业务编排与底层控制的职责边界，并补充与改动匹配的测试。代码格式遵循 `.clang-format`，可使用 `tools/format-source.ps1` 整理。提交前请确认测试通过、`git diff --check` 无空白错误，且未将私有模型、采集数据或凭据加入仓库。

## 许可证与致谢

本项目原创源码采用 **GNU General Public License v3.0 or later**（SPDX：`GPL-3.0-or-later`），正文见 [LICENSE](LICENSE)。Qt、VTK、QCustomPlot、QSS 等第三方组件和资源保留各自的版权与许可证声明；未随仓库分发的工程模型、点阵、标定和采集数据不在本项目源码许可授权范围内。

感谢 Qt、VTK 等开源项目，以及楚辉超、凌立瞳的指导和帮助。

作者：SuningJan · 邮箱：[1229419727@qq.com](mailto:1229419727@qq.com) · 项目：[Swimers/FOSD_Project](https://github.com/Swimers/FOSD_Project)


### Logging and diagnostics

src/logging provides structured asynchronous rotating logs, Windows MiniDump crash capture, and one-click sanitized diagnostic bundle export.
