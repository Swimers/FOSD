# YZX 五梁覆膜单胞

## 在三维窗口查看

1. 双击同目录的 `Start-YZX.cmd`。使用已构建的 Release 版，单独保存演示配置。首次启动采用 20 倍变形和自动范围合位移着色。普通启动沿用用户原设置。
2. 在三维显示的解算方法中选择 **FBG · YZX 五梁 30 点 IFE**。默认读取 `data/Model/YZX5.stl` 和同名 JSON。若已更改模型目录，可用“替换模型”选择生成的 STL。
3. 在左侧 **数据回放** 面板点击 **实测回放**，面板显示当前帧和总帧数。关闭面板后，可用三维工具栏的“数据回放”按钮重新打开。01、02、03 各有 138、139、140 次完整扫描，依次循环。源文件缺少时间戳，按最高 10 帧/秒演示，计算忙时等待上一帧完成。播放期间关闭实时轮询和录制。暂停后用“开始”继续，“停止回放”恢复原始几何。
4. 使用实时设备时先停止回放。选择串口波长数据源，在无载下置零，再启动解算和三维显示。每帧需包含 CH0、CH2、CH4、CH6、CH8 各 S0–S5。串口文本使用从零开始的编号，串口和 JCS 解析后为通道 1、3、5、7、9 各 1–6。MP 透传 ID，须满足同一内部编号。缺测、重复键和非正波长拒绝求解。置零只对本次加载有效，回放始终使用 00 均值，结束后恢复实时基准。

## 数据与坐标

从仓库根目录运行，Python 需安装 NumPy。模型、基准和采集文件留在本机 data 目录。原始 STL 保持不变。

默认生成用于实时显示的轻量 STL。用 STEP 杆件轴线、长度和外径生成 12 边管，简化内壁、孔和接头，外框上梁沿长度分 16 段，覆膜每个扇区分 24 行。当前模型由 129,564 节点、260,600 三角形降至 5,633 节点、10,464 三角形。坐标系、30 个测点位置和求解参数保持一致。重新生成后需重载模型，旧网格的节点编号不能沿用。已有旧文件的工作区也需运行下面的生成命令。

需要核对原装配细节时，在生成命令后追加 `--detailed --output build/yzx-detailed/data/Model`。对照测试时将 `YZX_MODEL_ROOT` 指向该 `build/yzx-detailed` 目录并设置 `YZX_DETAILED=1`。回放测试记录首帧后从接收数据到观察到显示结果更新的中位耗时，包含界面调度时间。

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

从仓库根目录运行。下列测试需要本地生成的模型和 MATLAB 参考文件。

```powershell
$env:YZX_MODEL_ROOT=(Get-Location).Path
$env:YZX_REFERENCE=(Resolve-Path ../YZX/三维重构分析/YZX-reference.json).Path
$env:YZX_SCREENSHOT=Join-Path (Get-Location) 'build/yzx-render.png'
$bin='build/fosd-widgets/bin/Release'
& "$bin/test_calculation.exe" yzxWavelengthOrdering yzxMeasuredScans yzxMatlab -o build/yzx-check.txt,txt
& "$bin/test_workbench_main.exe" yzxReplay -o build/yzx-replay.txt,txt
```

MATLAB 参考来自 R2023b 临时副本，缺失的 yueshu.m 按删除零约束行列处理。exp1 为 00 与 03 全文件分键均值，five 为带板仿真。各自核对 46 个自由度及 5 梁 × 5 个位置 × 6 个局部分量，绝对容差 10⁻⁷。另对 417 个完整扫描检查固定端和膜上标识点的有限位移。动态回放使用逐帧 float 波长，不能逐帧与全文件均值比较。
