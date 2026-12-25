# 2015 原始代码不删减 + 2022 详细 IMU 适配版重构

## 一、最重要的透明说明

1. `imu_film_real_data_reconstruction.m` 是你上传的 **533 行原始文件，字节完全不改动**。保留了全部读取、安装布局、三种曲面选项、原来的配置和绘图。
2. 你的原始文件 **并没有提供它调用的 `reconstruct_bspline_paper_from_normals.m` 外部核心源码**。因此本包有单独一份**重新编写的 2015 均匀双二次 B 样条求解器**，完成论文梯度方程、退化法向、锚点和公平能量（可关闭），以便原脚本可运行。它不是冒充你的电脑上未提供的原求解函数，也不能声称和那个未知源码在所有数值细节上完全一致。若你实际有原版同名核心文件，请用自己的文件替换本包的对应文件，再验证输出。原始脚本中另外一个非默认的 `sensorRegionBspline` 分支还调用 `reconstruct_bspline_from_normals.m`，本包没有收到其源码、也没有冒充它；默认 `paperBspline` 分支已提供独立核心实现。
3. 2022 年代码不压缩成单个黑箱脚本：参考曲面、Lagrange 基函数/一二阶导数、IMU 标定、约束矩阵、数值积分、残差/解析雅可比、LM迭代、求解可辨识性、结果诊断、单元自检分别放在不同 `.m` 文件。
4. 本代码是 2022 Talon–Pellegrino **几何表示与不可伸长约束的 IMU 适配版**。该论文 (24),(25) 使用光源相对测角，而你的 CSV 是 IMU 四元数；**不能把 IMU 法向正交式声称为论文原式 (24)(25) 的严格复现**。
5. 当前只有 8 个法向测量，任意复杂曲面不保证唯一。通过 `coreJacobianRank`、`coreJacobianNullity`、奇异值、不同初值和位移参考进行判断。
6. `data_0.csv` 初始时已弯曲，参考 `X0=u, Y0=v, Z0=B样条(u,v)` 是高度图模型的几何假设；如果初始真实材料长度不是投影长度，应使用独立三维参考测量建立严格的 `r0(u,v)`。未经扫描验证，结果不能称为绝对三维精度。

## 二、安装与运行

将压缩包中全部 `.m` 和 `data_0.csv` 放到 MATLAB 当前文件夹。

### 第一次只建立初始参考面

```matlab
run_2015_2022_full
```

会得到 `reference_2022_data_0_full.mat` 和初始面图。这个 MAT 保存 data_0 对应的参考控制点、8 个IMU的平均四元数、参考长度和切向内积。

### 添加变形数据

把新CSV直接放入相同目录，命名为 `data_1.csv`、`data_2.csv` 等。每个CSV应表示静态形状下一组IMU测量（不是单个文件内的快速动画）。

```matlab
out = run_2015_2022_full('data_1.csv');
```

自动重构所有 `data_1.csv`、`data_2.csv` 等：

```matlab
run_2015_2022_full
```

### 仍然运行你原来的2015程序

```matlab
imu_film_real_data_reconstruction
```

**这个原程序和原先一样只读取自己的 `cfg.targetCsv`（默认为 data_0.csv）**，它没有被偷偷修改成处理2022的方法。若你本机已有以前的 `reconstruct_bspline_paper_from_normals.m` 请保留或比较，不要无检查覆盖。

## 三、完整模块清单

| 文件 | 作用 |
|---|---|
| `imu_film_real_data_reconstruction.m` | 你原始的533行2015主程序，原样保留 |
| `reconstruct_bspline_paper_from_normals.m` | 缺失的2015外部求解器的**独立论文实现** |
| `bspline2015_evaluate.m` | 2015 B样条基函数、梯度、二阶导数、任意采样点 |
| `run_2015_2022_full.m` | data_0参考面、后续CSV、多次求解、保存、比较入口 |
| `imu2022_config.m` | 所有物理、传感器、网格、权重、收敛及边界配置 |
| `imu2022_read_csv.m` | 第2、28–31列解析，分组、四元数平均、离群点统计 |
| `imu2022_quat_to_rotm.m` | 四元数到世界系旋转矩阵 |
| `imu2022_lagrange_matrix.m` | 二维Lagrange插值节点、基函数、全部导数 |
| `imu2022_reference.m` | data_0原始法向→2015参考→2022控制点及误差统计 |
| `imu2022_constraint_model.m` | Eq. (13)–(15) 离散材料边/切向内积，4点Gauss积分 |
| `imu2022_residual_jacobian.m` | 实际IMU版测量方程/不可伸长残差和完整解析雅可比 |
| `imu2022_original_angle_constraints.m` | **单独完整实现2022原论文(24)(25)光源测角预测式及解析Jacobian**，因为CSV不包含光源角度，此模块不假造观测 |
| `imu2022_lm_solver.m` | LM阻尼、搜索、收敛、Jacobian秩与奇异值 |
| `imu2022_diagnostics.m` | XYZ、法向夹角、材料长度残差、无真值说明 |
| `imu2022_plots.m` | 中文初始/变形/2015对照、截面和求解诊断图 |
| `imu2022_selftest.m` | 零形变、已知平面、刚体旋转和解析雅可比有限差分检查 |

## 四、算法公式与索引

- Lagrange参考/当前曲面：`r(u,v)=sum_ij phi_ij(u,v) Q_ij`。`Q` 为 (Nu*Nv)×3，XYZ厘米。
- 2022 Eq.(13),(14)：对不可伸长网格每条材料线积分 `int|r_u|du` / `int|r_v|dv` 与参考值相等。
- 2022 Eq.(15)：网格节点 `r_u·r_v` 与参考一致。
- 光学原文：`imu2022_original_angle_constraints.m` 明确计算Eq.(24)(25)的`tan(alpha),tan(beta)`及对所有控制点的Jacobian，只有取得真实光学角度和光源位置后才可将其加入主求解。
- IMU适配：每个IMU使用 `n_meas·r_u/|r_u|=0`、`n_meas·r_v/|r_v|=0` 两式。测角传感器到光源的方向不存在，因此不直接使用原论文测角方程。
- `data_0` 的IMU安装方向与参考Lagrange理论法向之间可能有偏差。针对每只IMU，用 `R_current*R_ref'` 旋转参考**模型**法向得到目标法向。默认要求设备编号、安装位置不变且两次采集世界姿态基准一致。
- 刚体自由度：一个参考点XYZ和另一参考点相对Y确定数学参考系，不意味着50号IMU真的被固定。真实边界条件必须另行测量。
- 缺少真实三维扫描，输出的法向RMSE和长度残差只能评价内部一致性，不能当作真实形状误差。

## 五、自由度与实验参数

当前Lagrange配置 `Nu=4,Nv=3`，故三维未知量 **36** 个。8个IMU的法向正交约束 **16** 条。

不可伸长网格 `5×3`：U向长度约束 `(5-1)*3=12`，V向长度约束 `5*(3-1)=10`，方向内积约束 `5*3=15`，总共 **37** 条。核心方程 **53** 条；它们可能线性相关，**53条不意味着53个独立方程，更不证明36个未知数唯一可解**。具体秩必须看每帧求解结果。

4点Gauss-Legendre在每条材料边积分，不是随意取两个端点的欧氏距离。`wShapePrior=0` 是默认设置，**没有形状先验偏置**；在问题病态或噪声很大时可显式开启（例如0.01），但会影响结果。`wYawGauge=0` 默认也关闭；世界系法向在某些形状下已经约束了偏航旋转，应先分析核心雅可比的零空间再添加：

```matlab
cfgOverrides = struct('wShapePrior',0.01);
out = run_2015_2022_full('data_1.csv',cfgOverrides);
```

可以调整不可伸长网格（改变离散化和残差权重，不代表真值精度提高）：

```matlab
cfgOverrides = struct('NmetricU',7,'NmetricV',5,...
                      'forceRebuildReference',true);
out = run_2015_2022_full('data_1.csv',cfgOverrides);
```

参考文件包括控制网和不可伸长网格信息；更改后必须重建，防止错误复用长度常数。注意 `forceRebuildReference=true` 是有意重新计算初始面，不是改用 data_1 作为初始面。

## 六、输出

- `reference_2022_data_0_full.mat`：只来自data_0的参考几何和参考约束。
- `reference_2022_data_0_full.png`：初始2015→2022参考面转换对比。
- `reconstruction_data_1_full.mat`：两种方法的所有曲面XYZ、12个Lagrange控制点、法向数据、约束残差、LM历史、Jacobian秩与奇异值。
- `reconstruction_data_1_surfaces.png`：三张三维曲面图。
- `reconstruction_data_1_section.png`：中心截面。
- `reconstruction_data_1_diagnostics.png`：8只IMU法向拟合、材料边长变化、LM代价迭代。

**软件验证声明：** 当前环境无原生MATLAB/Octave。程序含数值自检，但首次在你的MATLAB版本运行仍需验证。绝不把静态源码检查说成MATLAB原生运行通过。

## 七、论文来源

- Yamaura, Y., Nanya, T., Imoto, H., Maekawa, T., *Shape reconstruction from a normal map in terms of uniform bi-quadratic B-spline surfaces*, Computer-Aided Design 63 (2015) 129–140.
- Talon, T., Pellegrino, S., *Inextensible Surface Reconstruction Under Small Relative Deformations from Distributed Angle Measurements*, International Journal of Computer Vision 130 (2022) 594–614, DOI:10.1007/s11263-021-01552-x.

关键对照：2022 Eqs.(13)–(15) 属于本包的材料约束；原文Eqs.(24)–(25) 为光源角度模型，本包改用IMU正交方程；因此是适配实现，不是传感器模型的原样复现。
