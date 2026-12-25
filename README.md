
# FOSD 光纤传感解调仪上位机

FOSD（Fiber Optic Sensing Demodulator）支持 STL 模型预览和 VTK 三维变形显示。FBG 预设包括 IFE、三通道机翼和 YZX 五梁 30 点 IFE。两种 IMU 预设使用八路四元数，分别输出相对高度变化和带固定零高基准的曲面。

当前发行版本为 **[V3.6.8](Release/V3.6.8.md)**（[下载 Windows x64 发行包](https://github.com/Swimers/FOSD/releases/tag/V3.6.8)），主要应用入口是 **FOSD-Classic-QWidgets**。项目采用 C++11、Qt 5.12.2、VTK 8.2 和 CMake，当前构建预设面向 Windows x64 / MSVC 2017。

许可证：[GNU GPL v3 或更新版本（GPL-3.0-or-later）](LICENSE)。

源码与真实工程数据分开管理：仓库中的 `data` 仅保留 QSS 样式与许可证，模型、点阵、标定和采集数据由使用者在本地提供。详细边界见 [私有数据说明](doc/architecture/private-data-boundary.md)。

## 功能与应用入口

| 能力 | 当前实现 |
| --- | --- |
| 通信 | 串口指令收发、UDP 数据报、TCP 流式拆包及独立 IMU 串口采集 |
| 协议解析 | MP / JCS 波长协议及八路 Modbus RTU 姿态轮询，发布只读数据帧 |
| 标定与解算 | HYY IFE 支持波长置零、通道重排、比例与偏置。IMU B 样条支持参考帧和薄膜逐点相对位移解算 |
| 三维显示 | FBG / IMU 解算方法切换、STL 导入、变形倍率、位移着色、相机、选点和持续显示标记 |
| 数据存储 | CSV / SQLite，支持原始波长、标定后的硬件数据、完整轮询的 IMU 四元数及模型点位移 |
| 参数配置 | 分区 INI、统一读写接口、参数校验、默认模板与运行配置分离 |
| Classic 界面 | Designer `.ui` 表单、三层 MVP、深浅主题、通信日志、波长曲线、IMU 设备状态和姿态表 |
| 验证工具 | [五梁实测数据 UDP 回环工具](tools/yzx/README.md)、模块测试、通信至存储的全链路测试及工作台集成测试 |

| 应用 | configure 预设 | 说明 |
| --- | --- | --- |
| `FOSD-Classic-QWidgets` | `fosd-widgets` | 完整业务主界面，开发和联调优先使用此入口 |
| `FOSD` | `windows-msvc2017` | 兼容原可执行文件名称，与 Classic 版本共用业务入口 |
| `communication-assistant-QML` | `communication-assistant-QML` | 独立 QML 通信助手 |
| `CommunicationAssistantWidgets` | `communication-assistant-widgets` | 独立 QWidgets 通信助手 |

FBG 逆有限元算法通过 `IFrameIFE` 提供统一的逐点位移接口。软件测试覆盖协议、录制和三维解算方法切换，物理精度需结合实际设备、安装和模型验证。

## 架构与数据流

Classic 前端采用 **View → Presenter → WorkbenchModel**：View 负责表单展示，Presenter 负责交互和展示状态，Model 编排 `src` 中的业务 Control。通信、协议、解算、存储与可视化保持为可复用的独立模块。

```mermaid
flowchart LR
    Device[解调仪 / 回环模拟器] --> Protocol[波长接收与解析]
    Imu[八路 IMU] --> Poller[Modbus RTU 四元数轮询]
    Protocol --> WaveFrames[只读波长快照]
    Poller --> ImuFrames[只读 IMU 快照]
    WaveFrames --> Calculation[calculation：FBG · IFE / IMU · B 样条位移 / IMU · B 样条直接曲面]
    ImuFrames --> Calculation
    Calculation --> Results[CalculationRepository：只读解算结果]
    Protocol --> Storage[storage：CSV / SQLite]
    Poller --> Storage
    Calculation --> Storage
    Results --> Visualization[visualization：VTK 形变与交互]
```

`ProtocolControl` 管理通信/解析工作线程，集成模式下 `ConnectWorker` 与 `ProtocolWorker` 在同一线程内处理数据。解算在独立工作线程运行，存储写入由该线程托管；VTK 渲染和界面交互在 GUI 线程进行。共享仓库通过线程锁及只读快照提供跨模块访问。

三类点分别管理：**KeyPoints** 是默认包含全部模型点的集合，不创建 Actor；**SelectedPoints** 是受关键点集合约束的当前选中点；**DisplayedPoints** 是独立的持续显示集合，可包含关键点和模型外固定坐标点，初始为空。

## 开发环境配置

### 安装与校验

| 依赖 | 要求 |
| --- | --- |
| 操作系统 | 当前预设面向 Windows x64，图形界面需要可用的 OpenGL 环境 |
| 编译器 | Visual Studio 2017，安装「使用 C++ 的桌面开发」、MSVC v141 x64 工具集和 Windows SDK |
| CMake | 3.20 或以上，将独立安装的 `bin` 加入 `PATH`；本机已验证 4.4.4 |
| Qt | 5.12.2 `msvc2017_64`，包含 Core、Widgets、Network、SerialPort、Sql、OpenGL、PrintSupport、Test |
| VTK | 8.2，匹配 Qt / MSVC / x64，包含 `QVTKOpenGLNativeWidget` 所需的 Qt 支持模块 |
| 可选依赖 | QML 助手需要 Qml、Quick、QuickControls2；公开数据检查脚本使用 Python 3 |

从 Visual Studio 2017 的 **x64 Native Tools Command Prompt** 启动 `powershell -NoLogo`，确认编译器和 CMake 可用。

```powershell
where.exe cl
where.exe cmake
cmake --version
```

仓库中的 VTK SDK 为裁剪版本，运行 DLL 需另行准备。当前 Windows 配置要求 `lib` 同时包含 Debug 和 Release 链接库，`bin` 中的运行 DLL 须匹配所运行的配置。Qt 套件应包含 `lib/cmake/Qt5`、`bin` 和 `plugins`，其中 `platforms` 提供窗口插件，`sqldrivers` 提供 SQLite 插件。

### 首次构建、测试与运行

在仓库根目录配置 **Classic 完整版本**。将示例路径替换为本机 Qt 套件和 VTK SDK 的安装位置。若 VTK 的运行库单独存放，将 `$vtkBin` 指向实际 DLL 目录。

```powershell
git clone https://github.com/Swimers/FOSD_Project.git
cd FOSD_Project
cmake --list-presets=all

$qtRoot = 'C:/Qt/5.12.2/msvc2017_64'
$vtkRoot = 'C:/Deps/VTK-8.2'
$vtkBin = "$vtkRoot/bin"
$env:PreferredToolArchitecture = 'x64'

cmake --preset fosd-widgets `
    -DFOSD_QT_ROOT="$qtRoot" `
    -DFOSD_VTK_TYPES_INCLUDE_DIR="$vtkRoot/include/vtk-8.2" `
    -DFOSD_VISUALIZATION_VTK_ROOT="$vtkRoot" `
    -DFOSD_VISUALIZATION_VTK_RUNTIME_DIR="$vtkBin"

cmake --build --preset fosd-widgets-release

$env:PATH = "$qtRoot/bin;$vtkBin;$env:PATH"
& ./build/fosd-widgets/deploy/Release/FOSD-Classic-QWidgets.exe
```

日常验证使用核心快测。改动工作台或准备发布时，构建完整回归所需目标并运行全套测试。

```powershell
cmake --build --preset fosd-widgets-fast-release
ctest --preset fosd-widgets-fast-release

cmake --build --preset fosd-widgets-full-release
ctest --test-dir build/fosd-widgets -C Release -j 4 --output-on-failure
```

完整图形测试需要可用桌面和 OpenGL 上下文。仅验证核心模块时可使用独立的 `fosd-core` 配置，无需 VTK 渲染库和 Qt Widgets。测试分组和命令见[构建预设说明](doc/user-guides/build-presets.md#配置构建与测试)。

调试时使用 `cmake --build --preset fosd-widgets-debug`，运行 `build/fosd-widgets/bin/Debug/FOSD-Classic-QWidgets.exe`。完整 Debug 回归使用 `fosd-widgets-full-debug` 构建，再以 `-C Debug` 运行测试。启动前确认 `PATH` 和已部署的 DLL 对应当前配置。若 Qt 报告缺少窗口或 SQLite 插件，可在当前终端设置 `$env:QT_PLUGIN_PATH = "$qtRoot/plugins"` 并检查对应插件是否已安装。

### IDE 配置与调试

**Visual Studio 2017** 可以打开配置生成的 `build/fosd-widgets/FOSD.sln`。选择 `x64` 和 `Debug`，将 `FOSD-Classic-QWidgets` 设为启动项目。CMake 会为该目标生成包含 Qt 和 VTK DLL 路径的调试环境。

**VS Code** 使用 C/C++ 和 CMake Tools 扩展，从已配置 `PATH` 的开发终端运行 `code .`，打开仓库根目录。工作区的 `cmake.cmakePath` 应指向上面校验过的 CMake。若本机 Qt / VTK 路径与默认值不同，可在根目录创建本地 `CMakeUserPresets.json`，将安装路径写入用户预设。

```json
{
  "version": 2,
  "configurePresets": [{
    "name": "fosd-local",
    "inherits": "fosd-widgets",
    "binaryDir": "${sourceDir}/build/fosd-widgets-local",
    "cacheVariables": {
      "FOSD_QT_ROOT": "C:/Qt/5.12.2/msvc2017_64",
      "FOSD_VTK_TYPES_INCLUDE_DIR": "C:/Deps/VTK-8.2/include/vtk-8.2",
      "FOSD_VISUALIZATION_VTK_ROOT": "C:/Deps/VTK-8.2",
      "FOSD_VISUALIZATION_VTK_RUNTIME_DIR": "C:/Deps/VTK-8.2/bin"
    }
  }],
  "buildPresets": [{
    "name": "fosd-local-debug",
    "configurePreset": "fosd-local",
    "configuration": "Debug"
  }]
}
```

在 CMake Tools 中选择 `fosd-local` 和 `fosd-local-debug`，配置后将调试目标设为 `FOSD-Classic-QWidgets`。本机依赖路径与默认预设一致时，也可直接选择 `fosd-widgets` 和 `fosd-widgets-debug`。将 `C_Cpp.default.configurationProvider` 设为 `ms-vscode.cmake-tools`，由 CMake Tools 提供头文件路径和编译定义。

切换编译器或 Qt / VTK 套件后，使用独立构建目录重新配置。更多预设及编辑器诊断见 [构建说明](doc/user-guides/build-presets.md)。

## 无设备验证与基本流程

无需真实设备即可运行波长协议回环自检：

```powershell
cmake --build --preset fosd-widgets-release --target MPWavelengthSimulator
& ./build/fosd-widgets/bin/Release/MPWavelengthSimulator.exe --self-test
```

模拟器仅向 `127.0.0.1` 发包。与主界面联调时，在通信页选择 UDP、本地地址 `127.0.0.1`、本地端口 `9000`；目标地址填 `127.0.0.1`、目标端口填 `9001`，打开网络后执行：

```powershell
& ./build/fosd-widgets/bin/Release/MPWavelengthSimulator.exe --port 9000 --count 100 --interval 20
```

先在波长表和日志中确认收包与解析，再按设备数据配置参考波长、标定系数和通道映射，导入本地 STL 模型，启用解算与三维显示，并按需开启存储。模拟器不会自动完成标定或导入模型；详细参数及自检范围见 [模拟器说明](tools/mp-wavelength-simulator/README.md)。

## IMU · B 样条重构

1. 在 **IMU 采集**页选择串口和与设备一致的波特率，点击 **开始采集**。上位机按 Modbus RTU 地址 `0x50`–`0x57` 顺序读取 `[w, x, y, z]` 四元数。八只设备均有效返回后发布一轮完整数据，可在姿态表中检查状态和接收时间。
2. 在 **三维变形场 → 解算方法**中选择 **IMU · B 样条位移**。让薄膜保持初始形状并静止，再导入与初始形状一致的本地 STL。导入有效模型后，上位机会在收到完整轮询帧时建立参考。也可使用 **采集 IMU 参考帧**手动更新参考。确认参考帧已设置后，点击 **开始显示**。IMU 串口断开后需重新建立参考。
3. 选择 **IMU · B 样条直接曲面**时，导入重构域内的 STL 并收到完整 IMU 帧后即可点击 **开始显示**。该模式以重构域左下角为零高，按 1:1 显示曲面。信息面板显示曲面高度范围，选点可查看曲面坐标。位移着色与变形倍率控件在此模式下停用。

原始四元数可在 **IMU 采集 → 数据保存**中写入 CSV 或 SQLite。

STL 顶点坐标按毫米解释，并与 IMU 安装坐标系对齐。当前重构域为 **X 50–850 mm、Y 110–510 mm**，网格顶点须全部位于该范围内。例如，初始状态为平整薄膜时，可使用这一范围内 **800 × 400 mm、Z = 0** 的平面网格。八个测点按 4×2 排列，两行的 Y 为 210、410 mm，每行的 X 为 150、350、550、750 mm。

换装传感器后，在 **IMU 采集 → IMU 安装顺序标定** 中，按 X、Y 坐标为每个安装位置选择实际的 Modbus 地址（`0x50`–`0x57`），每个地址使用一次。点击 **保存并应用** 后，重构会立即使用新映射，并写入本地 `config/parameters.ini` 的 `[calculation.imu]` 节。**恢复默认顺序** 会填回按地址递增的排列，仍需点击 **保存并应用**。相对位移和直接曲面共用映射，换序后请重新采集相对位移参考帧。 [安装顺序配置示例](doc/architecture/calculation-integration.md#imu-安装顺序标定)

B 样条由四元数估计测点法向，在固定的 X/Y 网格上拟合高度场，并将当前曲面与参考曲面的高度差 `Δz = z_t − z_0` 叠加到 STL 原高度。输出为模型坐标系的相对 Z 位移。 [C++ 求解器](src/calculation/imu/ImuBSplineIFE.cpp) · [MATLAB 参考实现](doc/references/IMU/IMU/reconstruct_bspline_paper_from_normals.m)

## 配置与本地数据

核心参数定义于 `src/config/CoreParameters.h`。`src/config/core-defaults.ini` 是源码默认模板，构建后复制到可执行文件目录的 `config/core-defaults.ini`；运行时修改写入 `config/parameters.ini`，不覆盖默认模板。`FOSD_CONFIG_FILE` 环境变量可指定独立运行配置，便于测试或多实例使用。

通道标定按当前算法的传感器输入顺序计算：

```text
校准波长[source] = 原始波长[source] × calibrationFactors[j] + calibrationOffsets[j]
输出应变[j] = strain(calibratedWavelength[channelIndices[j]])
```

偏置数组单位为 nm，默认为空，等价于全部为零。显式提供时须与映射等长，且全部为有限数值。设备连接、标定与存储仍需显式启用。接口、校验和配置恢复行为见 [核心参数](doc/architecture/core-parameters.md) 与 [解算说明](doc/architecture/calculation-integration.md)。

真实模型、点阵、标定与采集数据不随源码分发。`data` 下除 `QSS` 外的内容，以及历史构建副本和 FOSD 主程序 ZIP，均由忽略规则隔离。缺少工程模型不会阻止源码构建，运行时请自行导入有权使用的数据。提交前检查：

```powershell
python tools/check-public-data.py
python tools/check-public-data.py --history
git ls-files data
```

最后一项应只列出 QSS 资源。忽略规则和路径扫描不能替代保密审查，禁止将真实数据强制加入 Git；重新发布二进制前也应检查其资源与配置内容。历史数据已清理并重写提交 ID，协作者应重新克隆，避免将旧历史合并或推送回来。完整范围及服务器缓存处理事项见 [公开源码与私有数据边界](doc/architecture/private-data-boundary.md)。

## 目录与开发文档

```text
FOSD_Project/
├── apps/                     # 应用启动入口与可执行文件目标
├── ui/
│   ├── FOSD-Classic-QWidgets/ # application / model / features / common / controls / resources
│   ├── communication-assistant-QML/
│   └── CommunicationAssistantWidgets/
├── src/
│   ├── communication/        # 传输控制、工作器、拆包规则
│   ├── protocol/             # 协议解析器与帧发布
│   ├── core/Datamodel/       # 只读帧、模型、标定与解算结果仓库
│   ├── config/               # 分区 INI、参数定义与校验
│   ├── calculation/          # 波长标定、IFE、IMU B 样条与逐点位移
│   ├── storage/              # CSV / SQLite 写入
│   ├── visualization/        # 网格、形变、标量、标记、交互和场景
│   └── logging/              # 预留模块
├── test/                     # 后端模块与全链路测试
├── tools/                    # 回环模拟器、代码格式化及数据边界检查
├── Updater/                  # 独立 Windows 更新发布、下载和回滚组件
├── data/QSS/                 # 受 Git 跟踪的样式资源与许可证
├── lib/                      # 第三方依赖 SDK
├── doc/                      # 架构、协议、迁移与验证说明
├── cmake/                    # 平台构建设置
├── Release/                  # 发行说明与保留的模拟器文件
├── build/                    # 本地构建输出，不进入 Git
├── CMakeLists.txt
├── CMakePresets.json
└── LICENSE                   # GNU GPLv3 正文，项目采用 v3 或更新版本
```

| 文档 | 内容 |
| --- | --- |
| [开发文档入口](doc/README.md) | 各模块与历史记录索引 |
| [独立更新组件](Updater/README.md) | 远端发布、拉取、校验、替换、回滚及验证 |
| [Classic 界面](ui/FOSD-Classic-QWidgets/README.md) | 当前目录、MVP 分工和装配 |
| [三层 MVP 连接指南](doc/architecture/classic-mvp-ui-backend-connection.md) | View / Presenter / Model 的接口与状态传递 |
| [协议与共享数据](doc/architecture/protocol-integration.md) | 通信、解析及只读数据交换 |
| [存储对接](doc/architecture/storage-integration.md) | 线程托管、数据类型及写入扩展 |
| [关键点与拾取](doc/architecture/keypoint-picking-integration.md) | 三类点集合、标记与交互 |
| [场景与相机](doc/architecture/scene-environment-integration.md) | 网格、坐标轴、背景和相机 |

## 参与开发

修改前请先阅读对应模块说明，保持界面、业务编排与底层 Control 的职责边界。新增协议、存储方法或算法时通过现有接口扩展，并补充覆盖实际行为的测试；提交说明应包含修改目的、验证方式及使用限制。代码格式遵循 `.clang-format`，可使用 `tools/format-source.ps1` 整理。

提交前检查差异与暂存内容，运行相关测试及数据边界检查。使用合成数据或经过确认可公开的样例，避免将工程数据作为测试夹具、截图附件或发行包资源上传。

## 许可证

本项目原创源码采用 **GNU General Public License v3.0 or later**，即 GNU GPL 第 3 版或你选择的任何更新版本。SPDX 标识为 **`GPL-3.0-or-later`**，许可证正文见 [LICENSE](LICENSE)。

该许可证允许使用、学习、修改、分发及商业使用。再分发受 GPL 约束的软件及其修改版本时，应遵守对应源码提供、许可与版权声明保留等要求；软件按许可证约定不提供担保，具体权利与义务以许可证正文为准。

Qt、VTK、QCustomPlot、QSS 等第三方组件和资源保留各自的版权及许可证声明，使用与分发时需同时遵守对应条款。未随仓库分发的工程模型、点阵、标定和采集数据不在本项目源码许可的授权范围内，详见 [私有数据边界](doc/architecture/private-data-boundary.md)。

## 致谢与联系

感谢 Qt、VTK 等项目，以及楚辉超、凌立瞳的指导和帮助。

作者：SuningJan · 邮箱：[1229419727@qq.com](mailto:1229419727@qq.com) · 项目：[Swimers/FOSD_Project](https://github.com/Swimers/FOSD_Project)
