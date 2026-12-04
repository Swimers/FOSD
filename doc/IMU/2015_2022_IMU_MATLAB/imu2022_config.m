function cfg = imu2022_config(rootDir)
% IMU2022_CONFIG  所有可复现实验配置集中在此，不在不同模块中隐藏常数。
% 注意：若改变传感器位置、CSV姿态约定、控制点数、参考状态，必须重建参考文件。
if nargin < 1 || isempty(rootDir), rootDir = fileparts(mfilename('fullpath')); end
cfg.root = rootDir;
cfg.version = 'detailed-imu-adaptation-1.0';
cfg.referenceCSV = fullfile(rootDir,'data_0.csv');
cfg.referenceMAT = fullfile(rootDir,'reference_2022_data_0_full.mat');
cfg.forceRebuildReference = false;
cfg.panelSize_cm = [90 61];
cfg.sensorIDs = (50:57)';
% 50-53位于下排，54-57位于上排。材料坐标(厘米)，顺序不能变。
cfg.imuUV_cm = [15 21;35 21;55 21;75 21;15 41;35 41;55 41;75 41];
cfg.sensorGrid = [4 2];
cfg.pixelStep_cm = [20 20];
% 当前仅声称有IMU直接约束的80 x 40 cm区域，而非整块薄膜。
cfg.domain_cm = [5 85;11 51];
% 与原2015程序相同：均匀双二次B样条，不开启平滑正则项。
cfg.paper2015.lambda = 0;
cfg.paper2015.nzMin = 0.1;
cfg.paper2015.evalPerPixel = 18;
cfg.paper2015.weights = ones(4,2);
cfg.paper2015.anchorZ_cm = 0;
cfg.paper2015.anchorMode = 'firstIMU'; % 指定相对高度的零点；不改变坡度
% 2022插值节点。4x3=>12节点、36个3D位置未知量。
cfg.NlagU = 4;
cfg.NlagV = 3;
% 不可伸长网格独立于Lagrange节点数。
cfg.NmetricU = 5;
cfg.NmetricV = 3;
cfg.gaussOrder = 4;
cfg.outNu = 141;
cfg.outNv = 81;
% 四元数列，按用户原始脚本，第28:31列[w,x,y,z]。
cfg.quatCols = 28:31;
cfg.quatOrder = 'wxyz';
cfg.quatConvention = 'bodyToWorld';
cfg.minSamplesPerImu = 3;
cfg.outlierAngle_deg = 8;
cfg.warnAngleStd_deg = 3;
% 2022原论文的测角方程(24)(25)是光源视线测角。
% 本设备只有IMU，因此替换为两个局部法向-切向正交约束。
% 所有约束残差均采用无量纲归一化；权重决定冲突时如何取舍。
cfg.wNormal = 3;
cfg.wLength = 8;
cfg.wShear = 4;
cfg.wPositionGauge = 60;
cfg.wYawGauge = 0; % 默认关闭，绝对世界系法向可能已约束偏航；仅在秩分析后考虑开启
% 弱形状先验：不是论文原始测量方程，不可隐瞒，设置为0即可关闭。
cfg.wShapePrior = 0; % 默认关闭：避免人为压低真实形变量；按需求显式开启
cfg.positionScale_cm = 20;
% 仅消除刚体自由度的规范选择，不能解释为IMU50实际没有移动。
cfg.gaugeSensor = 1;
cfg.gaugeOtherSensor = 2;
% 真正的已知固定点可用用户独立测得的XYZ指定。默认空，不凭空假定四角固定高度。
cfg.physicalAnchorsUV_cm = zeros(0,2);
cfg.physicalAnchorsXYZ_cm = zeros(0,3);
cfg.wPhysicalAnchors = 50;
cfg.maxRelativeNormalAngle_deg = 25;
cfg.continuationSteps = 5;
cfg.warmStartPrevious = false; % 禁止默认结果依赖CSV处理顺序
cfg.lmMaxIter = 130;
cfg.lmGradientTol = 1e-9;
cfg.lmStepTol = 1e-9;
cfg.lmFtol = 1e-12;
cfg.lmMuInitial = 1e-3;
cfg.lmMuMaximum = 1e13;
cfg.lmMaxReject = 16;
cfg.runSelfTest = true;
cfg.exportFigures = true;
cfg.verbose = true;
end
