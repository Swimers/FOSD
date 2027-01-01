# YZX 五梁覆膜单胞

## 在三维窗口查看

1. 双击同目录的 `Start-YZX.cmd`。使用已构建的 Release 版，单独保存演示配置。首次启动采用 20 倍变形和自动范围合位移着色。普通启动沿用用户原设置。
2. 在三维显示的解算方法中选择 **FBG · YZX 五梁 30 点 IFE**。默认读取 `data/Model/YZX5.stl` 和同名 JSON。若已更改模型目录，可用“替换模型”选择生成的 STL。
3. 离线查看时，先停止两页录制，在“回放”面板打开解调仪 v2 的 CSV、SQLite 或 DB 文件，选择播放或单步。优先使用与 YZX 预设匹配的自由度帧。仅有波长帧时先确认参考波长与录制条件一致。操作见[统一回放指南](../../doc/user-guides/deformation-replay.md)。
4. 使用实时设备时先关闭回放文件。选择串口波长数据源，在无载下置零，再启动解算和三维显示。每帧需包含 CH0、CH2、CH4、CH6、CH8 各 S0–S5。串口文本使用从零开始的编号，串口和 JCS 解析后为通道 1、3、5、7、9 各 1–6。MP 透传 ID，须满足同一内部编号。缺测、重复键和非正波长拒绝求解。

`YZX5.json` 是模型配置，可选的 `referenceNm` 提供 30 个初始参考波长。缺少该字段时请先置零。`YZX5.replay.json` 供 UDP 模拟器和数值测试使用，文件回放面板只读取录制数据。

## UDP 本机实时联调

1. 按上文第 1、2 步启动上位机并加载五梁预设，关闭文件回放。默认模拟发送需要 `prepare.py` 生成的带 `referenceNm` 的模型配置和 417 帧数据。脚本以 `00.txt` 的均值生成初始基准。
2. 在“解调仪采集”页选择网口数据源（开关左侧），协议选 UDP。本地地址填 `127.0.0.1`，端口填 `9000`。目标地址填 `127.0.0.1`，目标端口填 `9001`，仅用于上位机主动发送。打开网络，点击“开始解算”。回到三维显示页，点击工具栏“开始”。
3. 单独双击 `Start-YZX-UDP.cmd`。脚本仅依赖 Python 3 标准库，优先使用 `py -3`。前 5 秒发送 `YZX5.json` 中的 30 个参考波长，随后循环发送 `YZX5.replay.json` 中的 417 帧。无需在加载阶段重新置零。按 Ctrl+C 停止发送。

默认间隔 100 ms，每轮 41.7 秒。每个 UDP 数据报是一帧 190 字节的小端 MP 波长数据，通道为 1、3、5、7、9，每通道测点 1–6。序号从 1 开始跨轮递增。收发地址均限定在 IPv4 本机回环。发送端使用临时源端口，按自己的时钟发送，不等待上位机完成渲染。可在采集页核对波长表，切换到三维页观察形态和位移变化。

从仓库根目录运行以下命令可更换接收端口、跳过无载阶段，或限制实测帧数。`--count` 不包括无载阶段，默认值 0 表示持续循环。用 `--model-dir` 可指定已有的模型数据目录。缺少数据文件时按下节生成。

```powershell
.\tools\yzx\Start-YZX-UDP.cmd --port 9000 --interval 100 --zero-seconds 0 --count 417
```

## 数据与坐标

从仓库根目录运行，Python 需安装 NumPy。模型、基准和采集文件留在本机 data 目录。原始 STL 保持不变。

默认生成用于实时显示的轻量 STL。用 STEP 杆件轴线、长度和外径生成 12 边管，简化内壁、孔和接头，外框上梁沿长度分 16 段，覆膜每个扇区分 24 行。当前模型由 129,564 节点、260,600 三角形降至 5,633 节点、10,464 三角形。坐标系、30 个测点位置和求解参数保持一致。重新生成后需重载模型，旧网格的节点编号不能沿用。已有旧文件的工作区也需运行下面的生成命令。

核对原装配细节时，在生成命令后追加 `--detailed --output build/yzx-detailed/data/Model`。运行数值测试时将 `YZX_MODEL_ROOT` 指向 `build/yzx-detailed`。

```powershell
python tools/yzx/prepare.py D:/Documents/GitHub/YZX
cmake --build build/fosd-widgets --config Release --target FOSD-Classic-QWidgets test_calculation test_workbench_main
```

- 输入为“新新单元.stl”、前次生成的“三维重构分析/YZX-reference.json”和“final/应变处理/00–03.txt”。生成器只读取参考文件中的 STEP 几何和 exp1 的测点、角度及截面位置，求解器不读取 MATLAB 位移答案。
- 以 STEP 实例 4 为上层中心参照。+Y 沿 7→4，+X 平行关节 20→1，+Z 由右手定则确定。原点为实例 4 原点沿 −Y 移动 15 mm。数据为毫米，变换按行向量计算 `(Pcad − cadOrigin) cadAxesᵀ`。五梁中心线对应实例 5、34、25、27、26，方向沿关节 20→1→29→21→22→23。24 所在固定边不单独求解。该起点是假设，可用 `--first 0..5` 循环调整。反向布设还需要复核各梁的测点顺序与转角符号。
- 实物直管长 898.89 mm，沿轴归一化到求解域 0–900 mm，保留连接件和层间距。上层外圈轴线位于 Y=0，下层 Y=−760 mm。上层长三角形沿杆长细分，六边形膜中面默认为 Y=15 mm，距最高连接件约 1 mm。可用 `--height` 调整显示高度。30 个小凸点是名义点位标识，按测点 x 投影，向内偏 15 mm，尺寸仅为示意。放大倍数只影响画面。
- 现场需确认覆膜标高、固定边、CH0 方向、各栅坐标、粘贴角和实际应变传递率。采用 shiyan.m 执行顺序，前四梁升序、末梁降序。梁 1 的注释与执行顺序不同。梁 3 曾出现仿真与测量负相关，需优先核查。

## 数值与显示边界

`src/calculation/fbg/YzxFiveIFE.cpp` 实现 IFrameIFE。每梁六个方向应变由 (λ−λ₀)/(0.78λ₀) 转换。用观测矩阵得到六截面应变，固定两端，保留 24 个节点自由度与 10 个内部转角，对 180 行最小二乘系统做 Givens QR。装载时建立传递矩阵，逐帧仅做矩阵乘法与插值。返回的 46 个值按节点全局六自由度和每梁两个局部内部转角排列，量纲为 mm 和 rad。逐点位移按接口输出 m，上位机转回 mm。

仅五梁由应变反演。梁表面叠加小转角贡献，膜内使用六分区的边界到中心插值，层间向下衰减，下层轴线以下固定。膜上 FBG 仍按原 MATLAB 等效梁测点解算。当前没有膜张力、滑移、温补或独立膜单元模型。不能用显示的膜内曲面直接判断实物精度。

## 回归检查

### UDP 外部发送与三维显示

Windows 下先完成模型生成和 Release 构建。在仓库根目录执行以下测试，测试程序会打开上位机窗口，使用独立配置、临时回环端口和上面的 CMD。无需另行启动模拟器或 MATLAB。

```powershell
$env:YZX_UDP_ROOT=(Get-Location).Path
$env:YZX_UDP_SCREENSHOTS=(Resolve-Path build).Path
$env:YZX_UDP_INTERVAL_MS='100'
& .\build\fosd-widgets\bin\Release\test_workbench_main.exe yzxUdpLoopback -o build/yzx-udp.txt,txt
Get-Content build/yzx-udp.txt
```

测试使用网口数据源、UDP 接收、五梁实时解算和 VTK 三维视图。每个数据报都核对来源、MP 序号、30 个测点编号和 float32 波长。发送 5 秒参考波长、完整一轮实测数据及下一轮的前 5 帧。测试还比较三个工况的 OpenGL 帧缓冲，检查第三节点 Y 向位移变化和循环后的最终帧。设置截图目录后保存 `yzx-udp-01.png` 至 `yzx-udp-03.png`。可省略截图目录以减少抓图开销。

测试间隔可设为 20 至 200 毫秒，默认 100 毫秒。日志中的 `parsed/solved/displayed` 包含参考阶段和跨轮帧，`first pass` 只统计首轮 417 帧。`displayed` 按三维网格更新信号统计不同源帧，延迟从协议层记录接收时间算到网格更新，未包含后续 GPU 绘制和屏幕刷新。

#### 本机联调记录

Windows x64 Release、Qt 5.12.2、轻量模型、20 倍变形、自动范围合位移着色，固定相机。各档各取一次完整实测循环，排除无载和跨轮帧。仅 10 Hz 档额外保存窗口截图。5 Hz 测试期间 Qt 报告了窗口尺寸随显示缩放变化。结果可用于选择演示速率，具体帧数会受机器负载和窗口大小影响。

| 发送频率 | 间隔 | 解析 | 解算 | 网格更新 | 已更新帧延迟中位数 / P95 |
|---|---:|---:|---:|---:|---:|
| 5 Hz | 200 ms | 417 | 417 | 417 | 41 / 65 ms |
| 10 Hz | 100 ms | 417 | 417 | 405 | 45 / 70 ms |
| 20 Hz | 50 ms | 417 | 417 | 402 | 42 / 65 ms |
| 50 Hz | 20 ms | 417 | 417 | 178 | 29 / 46 ms |

四档均通过序号、30 点波长、工况图像差异和跨轮检查。第三节点 Y 向位移在 −9.894 至 −2.607 mm 之间。三维视图按刷新周期读取最新结果，高频时会跳过部分中间帧。50 Hz 档的延迟仅覆盖已更新的 178 帧。如需逐帧观察，可用 `Start-YZX-UDP.cmd --interval 200`。

### MATLAB 对照与实测扫描

从仓库根目录运行。下列测试需要本地生成的模型和 MATLAB 参考文件。

```powershell
$env:YZX_MODEL_ROOT=(Get-Location).Path
$env:YZX_REFERENCE=(Resolve-Path ../YZX/三维重构分析/YZX-reference.json).Path
$bin='build/fosd-widgets/bin/Release'
& "$bin/test_calculation.exe" yzxWavelengthOrdering yzxMeasuredScans yzxMatlab -o build/yzx-check.txt,txt
```

MATLAB 参考来自 R2023b 临时副本，缺失的 yueshu.m 按删除零约束行列处理。exp1 为 00 与 03 全文件分键均值，five 为带板仿真。各自核对 46 个自由度及 5 梁 × 5 个位置 × 6 个局部分量，绝对容差 10⁻⁷。另对 417 个完整扫描检查固定端和膜上标识点的有限位移。
