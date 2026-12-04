function output = run_2015_2022_full(targetCsv,cfgOverrides)
% RUN_2015_2022_FULL  原始2015主程序不改动；新增论文2022详细IMU重构。
%
% 运行：
%   run_2015_2022_full                % data_0只建初始面；有data_1...则逐个重构
%   out=run_2015_2022_full('data_1.csv');
%   out=run_2015_2022_full('data_3.csv');
%   cfgOverrides=struct('wShapePrior',0,'NmetricU',7);
%   out=run_2015_2022_full('data_3.csv',cfgOverrides);
%
% 文件配置：data_0.csv必须是固定的初始状态；data_k.csv为后续同组IMU形变状态。
% 2015: Yamaura et al. 2015的均匀双二次B样条高度重构；
% 2022: Talon & Pellegrino 2022的Lagrange/不可伸长约束，
%       但角度测量模型改成实际IMU法向（研究适配版本，不能宣称逐式一致）。
%
% 强制限制：没有独立真实曲面位置测量，禁止报告绝对三维形状RMSE。
if nargin<1,targetCsv='';end
if nargin<2,cfgOverrides=struct();end
baseDir=fileparts(mfilename('fullpath'));
cfg=imu2022_config(baseDir);
if ~isstruct(cfgOverrides),error('cfgOverrides必须为struct');end
fields=fieldnames(cfgOverrides);
for i=1:numel(fields)
    if ~isfield(cfg,fields{i}),error('不支持的配置字段: %s',fields{i});end
    cfg.(fields{i})=cfgOverrides.(fields{i});
end
validateConfig(cfg);
fprintf('\n====== 2015原始方法保留 + 2022详细IMU适配重构 ======\n');
fprintf('薄膜 %.1f x %.1f cm; IMU 8只; 直接约束区域 %.1f x %.1f cm\n',...
    cfg.panelSize_cm(1),cfg.panelSize_cm(2),...
    diff(cfg.domain_cm(1,:)),diff(cfg.domain_cm(2,:)));

% 读取data_0、建立并锁定参考面：不能把后续任何data_1曲面当作参考面。
ref=loadOrBuildReference(cfg);
if cfg.runSelfTest
    selfTest=imu2022_selftest(ref,cfg);
    fprintf('基础自检: %s\n',selfTest.status);
end
paths=locateTargets(targetCsv,cfg.root);
if isempty(paths)
    fprintf('\n只检测到初始data_0，已建立参考。将data_1.csv放在此文件夹后再次运行。\n');
    fprintf('参考保存位置：%s\n',cfg.referenceMAT);
    output=ref;
    return;
end

output=cell(numel(paths),1);
Qprevious=ref.Q0_cm;
for k=1:numel(paths)
    curPath=paths{k};
    [~,name,~]=fileparts(curPath);
    fprintf('\n======== 当前变形数据: %s ========\n',name);
    d=imu2022_read_csv(curPath,cfg);
    modelNormal=calibrateRelativeNormals(ref,d,cfg);
    relativeAngle=acosd(max(-1,min(1,sum(modelNormal.*ref.normalModel0,2))));
    fprintf('相对data_0：法向角均值=%.3f°，最大值=%.3f°\n',...
        mean(relativeAngle),max(relativeAngle));
    if max(relativeAngle)>cfg.maxRelativeNormalAngle_deg
        warning('最大法向变化超过设置的小形变提示阈值 %.1f°；论文近似适用性需额外评估。',...
            cfg.maxRelativeNormalAngle_deg);
    end
    % 连续加载仅帮助避免局部极小值，不改变最终目标法向。
    if cfg.warmStartPrevious && k>1,Q=Qprevious;
    else,Q=ref.Q0_cm;end
    logs=cell(cfg.continuationSteps,1);
    for stage=1:cfg.continuationSteps
        fraction=stage/cfg.continuationSteps;
        nStep=(1-fraction)*ref.normalModel0+fraction*modelNormal;
        nStep=nStep./sqrt(sum(nStep.^2,2));
        [Q,logs{stage}]=imu2022_lm_solver(Q,ref,nStep,cfg);
        if cfg.verbose
            fprintf('载荷步%2d/%d：代价%.5g; %s\n',stage,cfg.continuationSteps,...
                logs{stage}.finalCost,logs{stage}.status);
        end
    end
    fullResult=imu2022_diagnostics(Q,ref,d,modelNormal,logs{end},cfg,curPath);
    fullResult.continuation=logs;
    fullResult.config=cfg;
    fullResult.data0Calibration.refNormalMismatch_deg=ref.referenceNormalMismatch_deg;
    fullResult.data0Calibration.bsplineToLagrangeRMS_cm=ref.bsToLagrangeHeightRMSE_cm;
    fullResult.frameName=name;
    outMat=fullfile(cfg.root,['reconstruction_' name '_full.mat']);
    save(outMat,'fullResult','-v7');
    try
        if cfg.exportFigures
            [~,refStemForPlot]=fileparts(ref.referenceCSV);
            imu2022_plots(ref,fullResult,cfg,fullfile(cfg.root,...
                ['reconstruction_' refStemForPlot '_to_' name]));
        end
    catch ME
        warning('绘图失败，不影响已保存的数学重构结果：%s',ME.message);
    end
    fprintf('2022法向拟合RMSE=%.4f°；材料长度RMS残差=%.6f%%；剪切内积归一化RMS=%.6g\n',...
        fullResult.metrics.normalFitRMSE_deg,...
        fullResult.metrics.materialLengthRMSE_pct,...
        fullResult.metrics.metricShearNormalizedRMS);
    fprintf('核心Jacobian秩/未知量: %d/%d；零空间=%d\n',...
        fullResult.metrics.solver.coreJacobianRank,...
        fullResult.metrics.solver.numUnknowns,...
        fullResult.metrics.solver.coreJacobianNullity);
    fprintf('2015法向拟合RMSE=%.4f°；2022相对初始最大位移=%.4f cm\n',...
        fullResult.current2015.normalFitRMSE_deg,...
        fullResult.metrics.maxPointDisplacement_cm);
    fprintf('完整结果文件：%s\n',outMat);
    fprintf('注意：以上残差和位移不等于对独立真值的三维形状误差！\n');
    output{k}=fullResult;Qprevious=Q;
end
if numel(output)==1,output=output{1};end
end

function validateConfig(cfg)
assert(isequal(size(cfg.imuUV_cm),[8 2]),'imuUV_cm必须为8x2');
assert(isequal(size(cfg.domain_cm),[2 2]),'domain_cm应为2x2');
assert(numel(cfg.sensorIDs)==8 && numel(unique(cfg.sensorIDs))==8,'8个IMU编号不能重复');
assert(cfg.NlagU>=2&&cfg.NlagV>=2,'Lagrange控制网至少2x2');
assert(cfg.NmetricU>=2&&cfg.NmetricV>=2,'不可伸长网格至少2x2');
assert(cfg.continuationSteps>=1&&mod(cfg.continuationSteps,1)==0,'连续加载步数必须为正整数');
assert(isfile(cfg.referenceCSV),'没有找到初始文件data_0.csv: %s',cfg.referenceCSV);
if any(cfg.imuUV_cm(:,1)<cfg.domain_cm(1,1)-1e-9)||...
   any(cfg.imuUV_cm(:,1)>cfg.domain_cm(1,2)+1e-9)||...
   any(cfg.imuUV_cm(:,2)<cfg.domain_cm(2,1)-1e-9)||...
   any(cfg.imuUV_cm(:,2)>cfg.domain_cm(2,2)+1e-9)
    error('传感器材料坐标在2022模型定义域外。');
end
end

function ref=loadOrBuildReference(cfg)
info=dir(cfg.referenceCSV);
stamp=[info.bytes,info.datenum];
buildSettings=referenceBuildSettings(cfg);
if isfile(cfg.referenceMAT) && ~cfg.forceRebuildReference
    S=load(cfg.referenceMAT,'ref');
    if ~isfield(S,'ref'),error('参考MAT不含ref，请重建。');end
    ref=S.ref;
    % 不允许静默继续使用另一份data_0或另一套网格的参考长度。
    if ~isfield(ref,'stamp')||~isequal(ref.stamp,stamp)||...
       ~isfield(ref,'buildSettings')||~isequaln(ref.buildSettings,buildSettings)||...
       ~strcmp(ref.version,cfg.version)
        error(['检测到data_0或参数已变更，但旧参考MAT仍存在。',...
            '使用cfgOverrides.forceRebuildReference=true显式重建，',...
            '或删除reference_2022_data_0_full.mat。']);
    end
    fprintf('已加载【固定】data_0参考曲面：%s\n',cfg.referenceMAT);
else
    fprintf('开始从data_0建立参考Lagrange曲面；此步骤只在首次或强制重建执行。\n');
    raw0=imu2022_read_csv(cfg.referenceCSV,cfg);
    ref=imu2022_reference(raw0,cfg);
    ref.stamp=stamp;
    ref.buildSettings=buildSettings;
    save(cfg.referenceMAT,'ref','-v7');
    fprintf('已保存参考MAT：%s\n',cfg.referenceMAT);
    fprintf('参考B样条拟合RMSE=%.4f°；B样条转Lagrange高度RMSE=%.5f cm\n',...
        ref.bspline2015.normalRMSE_deg,ref.bsToLagrangeHeightRMSE_cm);
    if cfg.exportFigures
        try
            imu2022_plots(ref,[],cfg,'');
        catch ME
            warning('参考图绘制失败，但MAT参考文件已保存: %s',ME.message);
        end
    end
end
end

function nTarget=calibrateRelativeNormals(ref,newData,cfg)
% data_0时姿态R0，当前时R1。假定世界坐标系和安装刚性一致，
% 则世界系相对姿态旋转为R1*R0'，将参考曲面计算的法向旋转得到目标法向。
% 这样data_0->data_0精确得到n_model0，
% 也明确标注：未对IMU安装软误差或世界坐标系漂移进行独立标定。
ns=size(ref.imuUV_cm,1);nTarget=zeros(ns,3);
for i=1:ns
    R0=imu2022_quat_to_rotm(ref.imu0.quaternionWXYZ(i,:),cfg.quatConvention);
    R1=imu2022_quat_to_rotm(newData.quaternionWXYZ(i,:),cfg.quatConvention);
    n=R1*R0.'*ref.normalModel0(i,:).';
    n=n/norm(n);
    nTarget(i,:)=n.';
end
end

function targets=locateTargets(targetCsv,root)
if ~isempty(targetCsv)
    candidate=char(targetCsv);
    if ~isfile(candidate),candidate=fullfile(root,candidate);end
    if ~isfile(candidate),error('找不到变形CSV：%s',candidate);end
    [~,nm,ext]=fileparts(candidate);
    if strcmpi([nm ext],'data_0.csv')
        error('data_0必须作为初始参考，不能在这里当作变形数据。');
    end
    targets={candidate};return;
end
fs=dir(fullfile(root,'data_*.csv'));
targets={};nums=[];
for i=1:numel(fs)
    mt=regexp(fs(i).name,'^data_(\d+)\.csv$','tokens','once');
    if isempty(mt),continue;end
    num=str2double(mt{1});
    if num<=0,continue;end
    targets{end+1,1}=fullfile(root,fs(i).name); %#ok<AGROW>
    nums(end+1,1)=num; %#ok<AGROW>
end
[~,order]=sort(nums);targets=targets(order);
end

function settings=referenceBuildSettings(cfg)
% 影响初始参考几何/参考长度/IMU姿态物理解释的参数全部纳入旧MAT校验。
settings=struct();
settings.panelSize_cm=cfg.panelSize_cm;
settings.sensorIDs=cfg.sensorIDs;
settings.imuUV_cm=cfg.imuUV_cm;
settings.pixelStep_cm=cfg.pixelStep_cm;
settings.domain_cm=cfg.domain_cm;
settings.NlagU=cfg.NlagU;settings.NlagV=cfg.NlagV;
settings.NmetricU=cfg.NmetricU;settings.NmetricV=cfg.NmetricV;
settings.gaussOrder=cfg.gaussOrder;
settings.paper2015=cfg.paper2015;
settings.quatOrder=cfg.quatOrder;
settings.quatConvention=cfg.quatConvention;
settings.quatCols=cfg.quatCols;
settings.outlierAngle_deg=cfg.outlierAngle_deg;
settings.gaugeSensor=cfg.gaugeSensor;
settings.gaugeOtherSensor=cfg.gaugeOtherSensor;
settings.physicalAnchorsUV_cm=cfg.physicalAnchorsUV_cm;
settings.physicalAnchorsXYZ_cm=cfg.physicalAnchorsXYZ_cm;
end
