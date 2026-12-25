%% three_methods_1m.m
% 1 m x 1 m自由薄膜。P21只定义原点，2022和Q8使用平均航向软约束。
% 2015采用高度梯度，2022为Lagrange适配实现，Q8为分片模型。
% 磁场全零不当作地磁测量；四元数辅助方向也不是实测地磁。
% MATLAB R2020b或更新版本，Optimization Toolbox (lsqnonlin)。
% 默认读取同目录data_2.csv；若不存在，将弹出窗口选择本次真实IMU CSV。
% normal_yaw要求平铺参考与实验采用同一安装和航向基准。
% 默认无实测坐标文件时正常重构，不生成虚假的位置RMSE。

clear; clc; close all;
thisDir=fileparts(mfilename('fullpath'));
if isempty(thisDir), thisDir=pwd; end

%% 1. 实验参数
cfg.csvFile=fullfile(thisDir,'data_11.csv');
if ~isfile(cfg.csvFile)
    [csvName,csvPath]=uigetfile({'*.csv','IMU实验CSV文件 (*.csv)'}, ...
        '选择本次真实IMU实验数据');
    if isequal(csvName,0)
        error('未选择真实IMU实验CSV。请将data_2.csv放在程序同目录，或重新运行并选择数据文件。');
    end
    cfg.csvFile=fullfile(csvPath,csvName);
end
cfg.quaternionOrder="wxyz";
cfg.quaternionConvention="bodyToWorld";
cfg.nzMin=0.10;
% 所有内部长度单位均为cm；左下角为(0,0)，X向右，Y向上。
cfg.panelLx_cm=100; cfg.panelLy_cm=100;
cfg.sensorX_cm=[12.5 37.5 62.5 87.5];
cfg.sensorY_cm=[75 25]; % 注意：先上排、后下排，与IMU编号顺序一致！
cfg.imuIdMap=["50" "51" "52" "53"; "54" "55" "56" "57"];
cfg.weights=ones(numel(cfg.sensorX_cm),numel(cfg.sensorY_cm));
cfg.lambda2015=0; cfg.evalGrid=[121 121];
% 统一完整材料参考区域（不是变形后投影的固定长宽）。
cfg.xlim_cm=[0 cfg.panelLx_cm]; cfg.ylim_cm=[0 cfg.panelLy_cm];
% 2015：4x3控制点（双二次、X向2个Patch）；2022：全局6x3节点。
% Q8：X向3个单元，Y向1个单元，共18个独立节点。
cfg.q8Nx=3;
cfg.lagX_cm=linspace(cfg.xlim_cm(1),cfg.xlim_cm(2),6);
cfg.lagY_cm=linspace(cfg.ylim_cm(1),cfg.ylim_cm(2),3);
% 两种非线性模型使用同一组54个度量约束点，网格与Q8公共边对齐。
cfg.metricXY_cm=commonMetricPoints(cfg.xlim_cm,cfg.ylim_cm);
% 独立评价点：5x5，从左到右、从上到下；仅输出预测，不参与重构。
[evX,evY]=ndgrid(0:25:100,100:-25:0);
cfg.evalPointXY_cm=[evX(:),evY(:)];
% 25个评价点按从上到下、每行从左到右编号，PointID=21应为左下角P21。
assert(isequal(cfg.evalPointXY_cm(21,:),[0 0]), ...
    '评价点编号与P21位置不一致，请检查evalPointXY_cm的编号顺序。');
% P21只消除平移，所有边缘均可变形。
cfg.anchorXY_cm=[0 0];
cfg.anchorZ_cm=0;
cfg.anchorIsPhysical=false;
% 可选独立真值文件（不改变原始IMU CSV格式）。坐标单位mm，必须为同一世界轴方向。
% 至少包含PointID,X_mm,Y_mm,Z_mm；建议同时保留ReferenceX_mm,ReferenceY_mm核对点位映射。
cfg.truthFile=fullfile(thisDir,'eval_truth.csv');
% relative：以参考点P21（PointID=21）做纯平移对齐，剩余24点评价；不拟合旋转或尺度。
% absolute：不对齐，要求真实物理锚点和统一的实测坐标系。
cfg.truthAlignment="relative";
cfg.truthRefPointID=21;
assert(isequal(size(cfg.imuIdMap),[numel(cfg.sensorY_cm),numel(cfg.sensorX_cm)]), ...
    'IMU编号矩阵须为行数(Y) x 列数(X)。');
assert(numel(unique(cfg.imuIdMap(:)))==numel(cfg.imuIdMap),'IMU编号重复。');
assert(all(cfg.sensorX_cm>=cfg.xlim_cm(1)&cfg.sensorX_cm<=cfg.xlim_cm(2)) && ...
       all(cfg.sensorY_cm>=cfg.ylim_cm(1)&cfg.sensorY_cm<=cfg.ylim_cm(2)), ...
       'IMU坐标超出参考区域。');
assert(all(cfg.anchorXY_cm>=[cfg.xlim_cm(1),cfg.ylim_cm(1)]) && ...
       all(cfg.anchorXY_cm<=[cfg.xlim_cm(2),cfg.ylim_cm(2)]),'锚点超出参考区域。');
assert(isequal(cfg.anchorXY_cm,[0 0]) && cfg.anchorZ_cm==0,'P21应为相对坐标原点。');
% ===== 可切换的观测模式 =====
% "auto": 有效地磁可用->重力+地磁；否则->重力+四元数辅助方向。
% "gravity_quat": 强制重力+四元数辅助方向，不使用真实磁力计。
% "gravity": 只用真实重力方向，不加入第二方向。
% "gravity_mag": 强制重力+真实地磁；磁场全部无效时主动报错。
% "normal": 2022/Q8只用四元数法向量（沿用原程序默认模式）。
% normal_yaw：三种方法使用平铺标定后的法向，2022/Q8另拟合平均航向。
cfg.observationMode="normal_yaw";
cfg.flatFile=fullfile(thisDir,'data_0.csv');
cfg.yawTolerance_deg=1; % 平均航向残差的软尺度，误差达到此值时残差为1

cfg.useQuatFallback=true;  % auto无有效磁场时是否使用四元数第二方向
cfg.gWorld=[0;0;1];        % 当前静态CSV比力朝世界+Z；正负必须同时一致
cfg.quatRefWorld=[1;0;0];  % 数学上的水平参考方向，不是地磁方向
cfg.magWorld=[];           % 若有独立标定的单位世界地磁方向，在此填写3x1；否则由有效磁场和姿态估计
cfg.minAccNorm_g=0.1;
cfg.minMagNorm=1e-6;       % 地磁数据单位沿用CSV，全零数据直接无效

% 观测残差组按样本数归一化。权重为残差乘数，平方后进入目标函数。
% 保留旧程序的归一化残差组权重，便于与之前实物实验对照。
% 54个度量点；Q8的2条公共边各取3个平滑采样点。
cfg.wNormal=20; cfg.wGravity=20; cfg.wSecond=20;
cfg.wMetric=2*sqrt(54/8);
cfg.wQ8Smooth=2*sqrt(6/8);
% P21采用变量消元。
cfg.wTinyReg=1e-3;         % 极弱XYZ正则化，不施加W形状先验
cfg.maxIterations=300; cfg.maxFunctionEvaluations=2e5; cfg.display='iter';

%% 2. 读取并核查原始IMU数据
raw=readIMUCsv(cfg.csvFile,cfg.quaternionOrder);
[sX,sY]=ndgrid(cfg.sensorX_cm,cfg.sensorY_cm);
sensorXYZ=[sX(:),sY(:),zeros(numel(sX),1)]; sensorXY=sensorXYZ(:,1:2);
% ndgrid按X优先展开；sensorY为[75 25]，因此坐标与50...57逐一对应。
imuIds=reshape(cfg.imuIdMap.',[],1);
[obs,sampleRows,dataTable]=prepareObservations(raw,imuIds,cfg);
normalObs=obs.normal;
normalMap=reshape(normalObs,numel(cfg.sensorX_cm),numel(cfg.sensorY_cm),3);
dataTable=addvars(dataTable,sensorXY(:,1),sensorXY(:,2),'After','IMU', ...
    'NewVariableNames',{'ReferenceX_cm','ReferenceY_cm'});
fprintf('P21为相对原点，所有边缘自由。\n');
fprintf('\n共同参考重构区域：X=%.1f~%.1f cm, Y=%.1f~%.1f cm, %.1f x %.1f cm\n', ...
    cfg.xlim_cm,cfg.ylim_cm,diff(cfg.xlim_cm),diff(cfg.ylim_cm));
fprintf('数据行数=%d；非零磁力计IMU数=%d/%d；第二方向：%s\n', ...
    numel(raw.id),sum(obs.magValid),numel(imuIds),char(obs.secondLabel));
disp(dataTable);
fprintf('本次为真实IMU数据重构：不读取有限元位移文件、不生成虚拟IMU、不添加人为噪声。\n');
switch obs.modeTag
    case "normal_yaw"
        fprintf('平铺参考 %s，平均相对航向 %.3f°，软约束尺度 %.2f°。\n', ...
            cfg.flatFile,rad2deg(obs.meanYaw),cfg.yawTolerance_deg);
    case "normal"
        fprintf('当前约束：实测四元数解算的法向量；加速度/磁力计仅作数据质量诊断，不进入重构残差。\n');
    case "gravity"
        fprintf('当前约束：实测加速度方向。\n');
    case "gravity_quat"
        fprintf('当前约束：实测加速度方向 + 四元数辅助方向（不是独立地磁测量）。\n');
    case "gravity_mag"
        fprintf('当前约束：实测加速度方向 + 有效磁力计方向。\n');
end

%% 3. 2015：双二次B样条高度曲面（算法保持旧版）
fprintf('\n========== 2015 B-spline ==========\n');
opts15=struct('lambda',cfg.lambda2015, ...
    'domainXY',[cfg.xlim_cm;cfg.ylim_cm], ...
    'weights',cfg.weights,'nzMin',cfg.nzMin,'evalGrid',cfg.evalGrid);
t=tic;
res15=reconstructBspline2015(cfg.sensorX_cm,cfg.sensorY_cm,normalMap,opts15);
time15=toc(t);
assert(max(abs(res15.domainXY(:)-reshape([cfg.xlim_cm;cfg.ylim_cm],[],1)))<1e-10, ...
    '2015的参考区域与共同区域不一致。');

%% 4. 2022：全局6x3 Lagrange三维曲面
fprintf('\n========== 2022 Lagrange adapted ==========\n');
lagNodes=makeTensorNodes(cfg.lagX_cm,cfg.lagY_cm);
lagModel=struct('type',"lagrange",'xNodes',cfg.lagX_cm,'yNodes',cfg.lagY_cm, ...
    'nodes0',[lagNodes,zeros(size(lagNodes,1),1)],'elements',[], ...
    'bounds',[cfg.xlim_cm;cfg.ylim_cm]);
t=tic;
[lagNodesFit,info22]=solveSurfaceModel(lagModel,sensorXYZ,obs,cfg);
time22=toc(t);
res22=evaluateModelGrid(lagModel,lagNodesFit,cfg.xlim_cm,cfg.ylim_cm,cfg.evalGrid(1),cfg.evalGrid(2));

%% 5. 分片Q8（3个单元）
fprintf('\n========== Q8 patch model ==========\n');
[q8Nodes0,q8Elements,q8Bounds]=makeQ8Mesh(cfg.q8Nx,cfg.xlim_cm,cfg.ylim_cm);
q8Model=struct('type',"q8",'nodes0',q8Nodes0,'elements',q8Elements,'bounds',q8Bounds);
t=tic;
[q8NodesFit,infoQ8]=solveSurfaceModel(q8Model,sensorXYZ,obs,cfg);
timeQ8=toc(t);
resQ8=evaluateModelGrid(q8Model,q8NodesFit,cfg.xlim_cm,cfg.ylim_cm,cfg.evalGrid(1),cfg.evalGrid(2));

%% 6. 统一诊断
method=["2015 B-spline";"2022 Lagrange";"Q8"];
frames={frames2015(res15,sensorXY),predictFrames(lagModel,lagNodesFit,sensorXY), ...
    predictFrames(q8Model,q8NodesFit,sensorXY)};
normalRMSE=nan(3,1); gravityRMSE=normalRMSE; secondRMSE=normalRMSE;
normalAngles=nan(numel(imuIds),3); gravityAngles=normalAngles; secondAngles=normalAngles;
for k=1:3
    R=frames{k};
    [normalRMSE(k),normalAngles(:,k)]=angularRMSE(normalFromFrames(R),normalObs);
    [gravityRMSE(k),gravityAngles(:,k)]=angularRMSE(predictBodyDirections(R,obs.gWorld),obs.gravity);
    if any(obs.secondMask)
        db=predictBodyDirections(R,obs.secondWorld); db(~obs.secondMask,:)=NaN;
        [secondRMSE(k),secondAngles(:,k)]=angularRMSE(db,obs.secondBody);
    end
end
runtime_s=[time15;time22;timeQ8];
metricRMS=[NaN;info22.metricRMS;infoQ8.metricRMS]; % 无量纲，未加权
exitFlag=[NaN;info22.exitflag;infoQ8.exitflag];
anchorError_mm=10*[abs(height2015AtPoints(res15,cfg.anchorXY_cm)-cfg.anchorZ_cm); ...
    info22.anchorError_cm;infoQ8.anchorError_cm];
resultTable=table(method,normalRMSE,gravityRMSE,secondRMSE,metricRMS,runtime_s,exitFlag,anchorError_mm, ...
    'VariableNames',{'Method','NormalRMSE_deg','GravityRMSE_deg','SecondDirectionRMSE_deg', ...
    'MetricResidualRMS','Runtime_s','ExitFlag','AnchorError_mm'});
if obs.modeTag=="normal_yaw"
    resultTable.MeasuredMeanYaw_deg=repmat(rad2deg(obs.meanYaw),3,1);
    resultTable.PredictedMeanYaw_deg=[NaN;rad2deg(meanHeading(frames{2}));rad2deg(meanHeading(frames{3}))];
    resultTable.MeanYawError_deg=mod(resultTable.PredictedMeanYaw_deg-resultTable.MeasuredMeanYaw_deg+180,360)-180;
end
assert(all(anchorError_mm<1e-7),'共同锚点消元校验失败。');
fprintf('\n三种方法诊断（角度为测点拟合误差，不是真实三维位置误差）：\n');
fprintf('第二方向的含义：%s\n',char(obs.secondLabel));
disp(resultTable);
imuErrorTable=table(imuIds,normalAngles(:,1),normalAngles(:,2),normalAngles(:,3), ...
    gravityAngles(:,1),gravityAngles(:,2),gravityAngles(:,3), ...
    secondAngles(:,1),secondAngles(:,2),secondAngles(:,3), ...
    'VariableNames',{'IMU','Normal2015_deg','Normal2022_deg','NormalQ8_deg', ...
    'Gravity2015_deg','Gravity2022_deg','GravityQ8_deg','Second2015_deg','Second2022_deg','SecondQ8_deg'});
imuErrorTable=addvars(imuErrorTable,sensorXY(:,1),sensorXY(:,2),'After','IMU', ...
    'NewVariableNames',{'ReferenceX_cm','ReferenceY_cm'});
disp(imuErrorTable);
fprintf('2015：观测+原点矩阵秩=%d/%d；2022：%d节点；Q8：%d节点。\n', ...
    res15.observationRank,res15.controlCount,size(lagNodes,1),size(q8Nodes0,1));

%% 6.1 独立评价点预测（红点，尚未提供实测真值）
evalXY=cfg.evalPointXY_cm;
evalZ15=height2015AtPoints(res15,evalXY);
evalP22=evaluateModelAtPoints(lagModel,lagNodesFit,evalXY);
evalPQ8=evaluateModelAtPoints(q8Model,q8NodesFit,evalXY);
evalPointTable=table((1:size(evalXY,1)).',evalXY(:,1),evalXY(:,2), ...
    evalXY(:,1),evalXY(:,2),evalZ15, ...
    evalP22(:,1),evalP22(:,2),evalP22(:,3),evalPQ8(:,1),evalPQ8(:,2),evalPQ8(:,3), ...
    'VariableNames',{'PointID','ReferenceX_cm','ReferenceY_cm', ...
    'X2015_cm','Y2015_cm','Z2015_cm','X2022_cm','Y2022_cm','Z2022_cm', ...
    'XQ8_cm','YQ8_cm','ZQ8_cm'});
% 真值只在求解结束后读取，绝不参与姿态、模型或约束求解。
truthSummary=table(); truthPointTable=table();
if isfile(cfg.truthFile)
    [truthSummary,truthPointTable]=evaluateIndependentTruth(cfg,evalPointTable,method);
    fprintf('\n独立实测坐标评价（%s，以P21为相对参考）：\n',char(cfg.truthAlignment));
    disp(truthSummary);
elseif isfile(fullfile(thisDir,'eval_truth_template.csv'))
    fprintf('未找到eval_truth.csv：本次只输出25个红点的预测坐标；如需位置RMSE，请填写eval_truth_template.csv并另存为eval_truth.csv。\n');
end

%% 7. 三维重构曲面绘图：真正XYZ、公共坐标范围和色标
P15=[sensorXY,res15.Zsensor(:)];
P22=evaluateModelAtPoints(lagModel,lagNodesFit,sensorXY);
PQ8=evaluateModelAtPoints(q8Model,q8NodesFit,sensorXY);
surfaces={res15,res22,resQ8}; imuPoints={P15,P22,PQ8};
evaluationPoints={[evalXY,evalZ15],evalP22,evalPQ8};
xl=rangeWithMargin([res15.X(:);res22.X(:);resQ8.X(:)],1);
yl=rangeWithMargin([res15.Y(:);res22.Y(:);resQ8.Y(:)],1);
allZ=[res15.Z(:);res22.Z(:);resQ8.Z(:)];
zl=rangeWithMargin(allZ,1); cl=rangeWithMargin(allZ,0);
fig=figure('Color','w','Position',[50 50 1450 850]);
tiledlayout(fig,2,2,'TileSpacing','compact','Padding','compact');
titles={'2015年方法：双二次B样条曲面重构','2022年方法：全局拉格朗日曲面重构','Q8方法：分片曲面重构'};
colormap(fig,parula(256));
for k=1:3
    ax=nexttile; S=surfaces{k}; P=imuPoints{k};
    surf(ax,S.X,S.Y,S.Z,'EdgeColor','none'); hold(ax,'on');
    E=evaluationPoints{k};
    plot3(ax,E(:,1),E(:,2),E(:,3),'o','Color',[.72 .20 .16], ...
        'MarkerFaceColor',[.83 .33 .25],'MarkerSize',4);
    plot3(ax,P(:,1),P(:,2),P(:,3),'ks','MarkerFaceColor','w','MarkerSize',5);
    for i=1:numel(imuIds)
        text(ax,P(i,1),P(i,2),P(i,3),['  ' char(imuIds(i))], ...
            'FontSize',8,'Color','k','Clipping','on');
    end
    title(ax,titles{k}); xlabel(ax,'X / cm'); ylabel(ax,'Y / cm'); zlabel(ax,'Relative Z / cm');
    xlim(ax,xl); ylim(ax,yl); zlim(ax,zl); caxis(ax,cl);
    daspect(ax,[1 1 1]); view(ax,42,28); grid(ax,'on'); colorbar(ax);
end
ax4=nexttile;
bar(ax4,1:3,normalRMSE,0.6); xticks(ax4,1:3); xticklabels(ax4,cellstr(method));
ylabel(ax4,'Normal RMSE / deg'); title(ax4,'三种方法的法向量拟合误差对比'); grid(ax4,'on');
ylim(ax4,[0,max(1,max(normalRMSE)*1.20)]);
for k=1:3
    text(ax4,k,normalRMSE(k),sprintf('%.3f',normalRMSE(k)), ...
        'HorizontalAlignment','center','VerticalAlignment','bottom');
end
% 仅用于图形显示的中文观测模式名称，不改变实际观测约束。
switch obs.modeTag
    case "normal_yaw"
        modeTitleCN='平铺标定，2022与Q8约束平均航向';
    case "normal"
        modeTitleCN='仅四元数法向量约束';
    case "gravity"
        modeTitleCN='仅重力方向约束';
    case "gravity_quat"
        modeTitleCN='重力与四元数辅助方向约束（非实测地磁）';
    case "gravity_mag"
        modeTitleCN='重力与实测地磁方向约束';
    otherwise
        modeTitleCN=char(obs.modeTag);
end
sgtitle(fig,sprintf('三种方法曲面重构对比（自由边界，参考区域：%.0f × %.0f cm）｜%s', ...
    diff(cfg.xlim_cm),diff(cfg.ylim_cm),modeTitleCN), ...
    'Interpreter','none');

%% 8. 材料坐标X向剖面（模型预测的相对高度，并非实测真值）
fig2=figure('Color','w','Position',[100 100 1250 450]);
tiledlayout(fig2,1,3,'TileSpacing','compact','Padding','compact');
uu=linspace(cfg.xlim_cm(1),cfg.xlim_cm(2),241).';
sectionY=[max(cfg.sensorY_cm),mean(cfg.ylim_cm),min(cfg.sensorY_cm)];
sectionHeights=zeros(numel(uu),3,3);
clr=[0.25 0.42 0.72;0.85 0.38 0.15;0.18 0.60 0.36];
for j=1:3
    secXY=[uu,repmat(sectionY(j),numel(uu),1)];
    p22=evaluateModelAtPoints(lagModel,lagNodesFit,secXY);
    pq8=evaluateModelAtPoints(q8Model,q8NodesFit,secXY);
    sectionHeights(:,:,j)=[height2015AtPoints(res15,secXY),p22(:,3),pq8(:,3)];
    ax=nexttile; hold(ax,'on'); grid(ax,'on');
    for k=1:3
        plot(ax,uu,sectionHeights(:,k,j),'LineWidth',1.8,'Color',clr(k,:));
    end
    xlabel(ax,'Reference u / cm'); ylabel(ax,'Relative Z / cm');
    title(ax,sprintf('纵向剖面（参考坐标 v = %.1f cm）',sectionY(j)));
    xlim(ax,cfg.xlim_cm);
    if j==1, legend(ax,cellstr(method),'Location','best'); end
end
sgtitle(fig2,'三种方法纵向高度剖面对比（共同材料坐标）');
% 统一剖面Y轴；不强制中心支撑的高度和峰谷。
axList=findall(fig2,'Type','axes'); commonZ=rangeWithMargin(sectionHeights(:),0.5);
for k=1:numel(axList), ylim(axList(k),commonZ); end

%% 9. 输出数据与图片；按实际启用约束命名，避免两种模式相互覆盖
tag=char(obs.modeTag);
[~,csvBase,~]=fileparts(cfg.csvFile);
prefix=fullfile(thisDir,['real_IMU_1m8_' csvBase '_' tag]);
exportgraphics(fig,[prefix '_comparison.png'],'Resolution',300);
exportgraphics(fig2,[prefix '_profiles.png'],'Resolution',300);
writetable(resultTable,[prefix '_summary.csv']);
writetable(imuErrorTable,[prefix '_imu_errors.csv']);
writetable(dataTable,[prefix '_imu_observations.csv']);
writetable(evalPointTable,[prefix '_eval_points.csv']);
if ~isempty(truthSummary)
    writetable(truthSummary,[prefix '_truth_summary.csv']);
    writetable(truthPointTable,[prefix '_truth_errors.csv']);
end
save([prefix '_results.mat'],'cfg','obs','normalMap','dataTable','sampleRows', ...
    'sensorXYZ','res15','res22','resQ8','lagModel','q8Model','lagNodesFit','q8NodesFit', ...
    'info22','infoQ8','resultTable','imuErrorTable','imuIds','evalPointTable', ...
    'truthSummary','truthPointTable','sectionY','uu','sectionHeights');
fprintf('\n输出前缀：%s\n',prefix);
if isempty(truthSummary)
    fprintf('已输出25个评价点预测坐标；无独立实测坐标文件，不计算位置RMSE。\n');
else
    fprintf('已输出独立实测坐标误差；对齐方式：%s。\n',char(cfg.truthAlignment));
end

%% =========================== functions ===========================
function raw=readIMUCsv(path,order)
T=readtable(path,'TextType','string','VariableNamingRule','preserve');
if width(T)<31, error('CSV需包含至少31列：设备、加速度、磁场及四元数。'); end
dev=string(T{:,2});
ids=strings(height(T),1);
for k=1:height(T)
    tok=regexp(char(dev(k)),'(\d{2})\s*$','tokens','once');
    if ~isempty(tok), ids(k)=string(tok{1}); end
end
q=readNumericColumns(T,28:31);
if order=="xyzw", q=q(:,[4 1 2 3]); end
a=readNumericColumns(T,4:6); m=readNumericColumns(T,13:15);
raw=struct('id',ids,'q',q,'acc',a,'mag',m);
end

function A=readNumericColumns(T,cols)
A=nan(height(T),numel(cols));
for j=1:numel(cols)
    c=T{:,cols(j)};
    if isnumeric(c), A(:,j)=double(c); else, A(:,j)=str2double(string(c)); end
end
end

function [obs,sampleRows,dataTable]=prepareObservations(raw,ids,cfg)
N=numel(ids); normal=nan(N,3); gravity=normal; mag=normal; quatDir=normal; mWorldEach=normal;
accNorm=nan(N,1); sampleCount=zeros(N,1); qCount=sampleCount; gCount=qCount; mCount=qCount;
qSpread=nan(N,1); gravityQMismatch=nan(N,1); sampleRows=cell(N,1);
if cfg.observationMode=="normal_yaw"
    validateattributes(cfg.yawTolerance_deg,{'numeric'},{'scalar','real','finite','positive'});
    assert(isfile(cfg.flatFile),'请指定同一安装、同一航向基准下的平铺数据 cfg.flatFile。');
    flat=readIMUCsv(cfg.flatFile,cfg.quaternionOrder);
    calibratedFrames=zeros(3,3,N);
end
gW=cfg.gWorld(:)/norm(cfg.gWorld); qW=cfg.quatRefWorld(:)/norm(cfg.quatRefWorld);
for i=1:N
    mask=raw.id==ids(i); sampleCount(i)=sum(mask);
    q=raw.q(mask,:); q=q(all(isfinite(q),2)&vecnorm(q,2,2)>1e-8,:);
    if isempty(q), error('IMU %s 无有效四元数。',char(ids(i))); end
    qCount(i)=size(q,1); qm=meanQuaternion(q); R=quaternionRotation(qm,cfg.quaternionConvention);
    if cfg.observationMode=="normal_yaw"
        q0=flat.q(flat.id==ids(i),:);
        q0=q0(all(isfinite(q0),2)&vecnorm(q0,2,2)>1e-8,:);
        assert(~isempty(q0),'平铺参考缺少IMU %s的有效四元数。',char(ids(i)));
        R0=quaternionRotation(meanQuaternion(q0),cfg.quaternionConvention);
        % 从平铺时的IMU安装姿态恢复材料坐标系，局部X轴沿材料u方向。
        R=R*R0.';
        calibratedFrames(:,:,i)=R;
    end
    normal(i,:)=R(:,3).';
    if normal(i,3)<cfg.nzMin
        error('IMU %s 法向Z分量过小或朝下，请检查坐标约定和安装方向。',char(ids(i)));
    end
    a=raw.acc(mask,:); a=a(all(isfinite(a),2)&vecnorm(a,2,2)>cfg.minAccNorm_g,:);
    if isempty(a), error('IMU %s 无可用加速度方向，不能按当前静态方案比较。',char(ids(i))); end
    gCount(i)=size(a,1); accNorm(i)=mean(vecnorm(a,2,2));
    av=mean(a./vecnorm(a,2,2),1);
    if norm(av)<0.5, error('IMU %s 加速度方向变化过大。请使用静态数据段。',char(ids(i))); end
    if cfg.observationMode=="normal_yaw"
        av=av*R0.';
    end
    gravity(i,:)=av/norm(av);
    qSpread(i)=quaternionAngularStd(q,qm);
    gravityQMismatch(i)=angularRMSE(gravity(i,:),(R.'*gW).');
    quatDir(i,:)=(R.'*qW).';
    m=raw.mag(mask,:); m=m(all(isfinite(m),2)&vecnorm(m,2,2)>cfg.minMagNorm,:);
    mCount(i)=size(m,1);
    if ~isempty(m)
        mv=mean(m./vecnorm(m,2,2),1);
        if norm(mv)>0.5
            mag(i,:)=mv/norm(mv); mWorldEach(i,:)=(R*mag(i,:).').';
        end
    end
    sampleRows{i}=[qCount(i),qSpread(i),gCount(i),mCount(i)];
end
if any(abs(accNorm-1)>0.1)
    warning('加速度平均模长明显偏离1g；静态方向仍可归一化使用，但需检查标定/偏置/动态加速度。');
end
if any(gravityQMismatch>10)
    warning('实测加速度方向与四元数预测方向差异超过10度，请检查坐标约定或动态加速度。');
end
magValid=all(isfinite(mag),2);
obs=struct('normal',normal,'gravity',gravity,'gWorld',gW,'magValid',magValid, ...
    'magMeasured',mag,'magWorldEstimated',nan(3,1),'quatDirection',quatDir, ...
    'secondMask',false(N,1),'secondBody',nan(N,3),'secondWorld',nan(3,1), ...
    'secondLabel',"None (gravity only)",'modeTag',"gravity");
mode=cfg.observationMode;
if mode=="auto"
    if any(magValid)
        mode="gravity_mag";
    elseif cfg.useQuatFallback
        mode="gravity_quat";
        warning('磁场数据无效（全零或缺失）：启用四元数辅助方向，不称为真实地磁约束。');
    else
        mode="gravity";
        warning('磁场数据无效：仅使用真实加速度方向。');
    end
end
switch mode
    case "gravity_mag"
        if ~any(magValid)
            error('无法使用真实地磁约束：所有IMU的磁场方向均无效。请改用auto或gravity。');
        end
        if sum(magValid)<N, warning('部分IMU磁场无效，仅在有效IMU处使用地磁项。'); end
        if isempty(cfg.magWorld)
            mw=mean(mWorldEach(magValid,:),1).';
            if norm(mw)<0.5, error('各IMU估计的世界地磁方向不一致，请检查磁力计标定。'); end
            mw=mw/norm(mw);
            warning('世界地磁参考方向由有效磁力计与四元数估计，并非独立外部标定值。');
            obs.magWorldEstimated=mw;
        else
            mw=cfg.magWorld(:);
            if numel(mw)~=3 || any(~isfinite(mw)) || norm(mw)<1e-12
                error('cfg.magWorld须为非零有限3维世界参考向量。');
            end
            mw=mw/norm(mw);
        end
        if norm(cross(gW,mw))<0.1, error('世界地磁与重力近共线，不能稳定约束完整姿态。'); end
        obs.secondMask=magValid; obs.secondBody=mag; obs.secondWorld=mw;
        obs.secondLabel="Gravity + measured magnetic direction"; obs.modeTag="gravity_mag";
    case "gravity_quat"
        if norm(cross(gW,qW))<0.1, error('四元数辅助参考方向与重力不能共线。'); end
        obs.secondMask(:)=true; obs.secondBody=quatDir; obs.secondWorld=qW;
        obs.secondLabel="Gravity + quaternion reference (NOT measured magnetometer)";
        obs.modeTag="gravity_quat";
    case "gravity"
        % 只有重力方向，整体偏航不能由观测独立确定。
    case "normal_yaw"
        obs.modeTag="normal_yaw";
        obs.secondLabel="Mean relative yaw";
        obs.meanYaw=meanHeading(calibratedFrames);
    case "normal"
        obs.secondLabel="Quaternion normal only"; obs.modeTag="normal";
    otherwise
        error('未知观测模式：%s',char(cfg.observationMode));
end
dataTable=table(ids,sampleCount,qCount,gCount,mCount,accNorm,qSpread,gravityQMismatch, ...
    normal(:,1),normal(:,2),normal(:,3), ...
    'VariableNames',{'IMU','TotalRows','QuaternionRows','AccelRows','NonzeroMagRows', ...
    'MeanAccelNorm_g','QuaternionSpread_deg','AccelVsQuat_deg','nx','ny','nz'});
if mode=="normal_yaw"
    dataTable.RelativeYaw_deg=reshape(atan2d(calibratedFrames(2,1,:),calibratedFrames(1,1,:)),[],1);
end
end

function yaw=meanHeading(R)
% 取材料X轴水平投影的圆均值，避免跨越正负180度时角度跳变。
angles=atan2(R(2,1,:),R(1,1,:));
yaw=atan2(mean(sin(angles(:))),mean(cos(angles(:))));
end

function qm=meanQuaternion(q)
q=q./vecnorm(q,2,2);
[V,D]=eig(q.'*q); [~,k]=max(diag(D)); qm=V(:,k).';
if qm(1)<0, qm=-qm; end
end

function s=quaternionAngularStd(q,qm)
q=q./vecnorm(q,2,2); d=min(1,max(0,abs(q*qm.')));
s=std(2*acosd(d));
end

function R=quaternionRotation(q,convention)
q=q/norm(q); w=q(1); x=q(2); y=q(3); z=q(4);
R=[1-2*(y^2+z^2),2*(x*y-z*w),2*(x*z+y*w); ...
   2*(x*y+z*w),1-2*(x^2+z^2),2*(y*z-x*w); ...
   2*(x*z-y*w),2*(y*z+x*w),1-2*(x^2+y^2)];
if convention=="worldToBody", R=R.'; end
end

function nodes=makeTensorNodes(xn,yn)
[X,Y]=ndgrid(xn,yn); nodes=[X(:),Y(:)];
end

function lim=rangeWithMargin(v,pad)
v=v(isfinite(v)); if isempty(v), lim=[-1 1]; return; end
lim=[min(v)-pad,max(v)+pad];
if diff(lim)<1e-8, lim=lim+[-0.5 0.5]; end
end

function [nodes,elements,bounds]=makeQ8Mesh(nx,xlim,ylim)
xv=linspace(xlim(1),xlim(2),2*nx+1); yv=linspace(ylim(1),ylim(2),3);
id=zeros(3,2*nx+1); nodes=[];
for r=1:3
    for c=1:2*nx+1
        if r==2 && mod(c,2)==0, continue; end % 每个单元中心不是Q8节点
        id(r,c)=size(nodes,1)+1;
        nodes(end+1,:)=[xv(c),yv(r)]; %#ok<AGROW>
    end
end
elements=zeros(nx,8);
for e=1:nx
    c=2*e-1;
    elements(e,:)=[id(1,c),id(1,c+2),id(3,c+2),id(3,c), ...
        id(1,c+1),id(2,c+2),id(3,c+1),id(2,c)];
end
nodes=[nodes,zeros(size(nodes,1),1)];
bounds=[xlim;ylim];
end

function [nodesFit,info]=solveSurfaceModel(model,sensorXYZ,obs,cfg)
% 所有曲面在同一组材料坐标上预计算插值及导数矩阵。
[~,Du,Dv]=basisMatrices(model,sensorXYZ(:,1:2));
[~,Mu,Mv]=basisMatrices(model,cfg.metricXY_cm);
[A,~,~]=basisMatrices(model,cfg.anchorXY_cm);
cache=struct('Du',Du,'Dv',Dv,'Mu',Mu,'Mv',Mv);
target=[cfg.anchorXY_cm,cfg.anchorZ_cm];
% 两种网格均在P21处有一个节点，只消去该点的三个坐标。
fixed=all(model.nodes0==target,2);
assert(nnz(fixed)==1,'网格必须包含唯一的P21节点。');
free=find(~fixed);
P=eye(size(model.nodes0,1));
P=P(:,free);
base=model.nodes0;
base(free,:)=0;
cache.referenceNodes=model.nodes0;
if model.type=="q8"
    [cache.ELu,cache.ELv,cache.ERu,cache.ERv]=edgeDerivativeMatrices(model);
end
initialFree=cache.referenceNodes(free,:);
x0=initialFree(:);
fun=@(x)surfaceResidual(base+P*reshape(x,[],3),model,cache,obs,cfg);
opt=optimoptions('lsqnonlin','Display',cfg.display, ...
    'MaxIterations',cfg.maxIterations, ...
    'MaxFunctionEvaluations',cfg.maxFunctionEvaluations, ...
    'FunctionTolerance',1e-10,'StepTolerance',1e-10);
[x,resnorm,residual,exitflag,output]=lsqnonlin(fun,x0,[],[],opt);
nodesFit=base+P*reshape(x,[],3);
m=metricComponents(cache.Mu*nodesFit,cache.Mv*nodesFit);
info=struct('resnorm',resnorm,'residual',residual,'exitflag',exitflag, ...
    'output',output,'metricRMS',sqrt(mean(m(:).^2)), ...
    'metricMaxAbs',max(abs(m(:))), 'metricSampleCount',size(m,1), ...
    'anchorError_cm',norm(A*nodesFit-target), ...
    'freeVariableCount',numel(x));
J=cross(cache.Mu*nodesFit,cache.Mv*nodesFit,2);
info.minMetricJacobian=min(vecnorm(J,2,2));
if exitflag<=0
    warning('求解未正常收敛（exitflag=%d）；请检查输出。',exitflag);
end
if info.minMetricJacobian<0.1
    warning('部分度量采样点的曲面雅可比接近零，需检查曲面退化情况。');
end
end


function r=surfaceResidual(nodes,model,cache,obs,cfg)
R=framesFromTangents(cache.Du*nodes,cache.Dv*nodes);
if obs.modeTag=="normal" || obs.modeTag=="normal_yaw"
    pred=normalFromFrames(R);
    rObs=scaledBlock(pred-obs.normal,cfg.wNormal);
    if obs.modeTag=="normal_yaw"
        % 对同一组IMU的预测与实测平均航向施加一个软约束，允许局部扭转。
        delta=meanHeading(R)-obs.meanYaw;
        rObs=[rObs;atan2(sin(delta),cos(delta))/deg2rad(cfg.yawTolerance_deg)];
    end
else
    % 加速度计静态输出是比力方向（此CSV为+Z），并非指向下方的重力向量。
    % 用世界+Z作为比力参考，和传感器归一化加速度比较，等价于将两边同时取负。
    gPred=predictBodyDirections(R,obs.gWorld);
    rObs=scaledBlock(gPred-obs.gravity,cfg.wGravity);
    if any(obs.secondMask)
        dPred=predictBodyDirections(R,obs.secondWorld);
        err=dPred(obs.secondMask,:)-obs.secondBody(obs.secondMask,:);
        rObs=[rObs;scaledBlock(err,cfg.wSecond)];
    end
end
% E,F,G对应第一基本形式：E=ru·ru, G=rv·rv, F=ru·rv。
rM=scaledBlock(metricComponents(cache.Mu*nodes,cache.Mv*nodes),cfg.wMetric);
% 保留原极弱平面正则化以稳定不可辨识自由度（尤其整体偏航）。
% 正则化参考位置取未变形平面。
rReg=scaledBlock(nodes-cache.referenceNodes,cfg.wTinyReg);
rSmooth=[];
if model.type=="q8" && cfg.wQ8Smooth>0 && ~isempty(cache.ELu)
    nL=normalFromFrames(framesFromTangents(cache.ELu*nodes,cache.ELv*nodes));
    nR=normalFromFrames(framesFromTangents(cache.ERu*nodes,cache.ERv*nodes));
    rSmooth=scaledBlock(nL-nR,cfg.wQ8Smooth);
end
r=[rObs;rM;rReg;rSmooth];
end

function r=scaledBlock(A,w)
% 每组残差按测点数归一化：平方和 = w^2 * 每测点平方误差的均值。
r=w*A(:)/sqrt(max(size(A,1),1));
end

function M=metricComponents(ru,rv)
M=[sum(ru.^2,2)-1,sum(rv.^2,2)-1,sum(ru.*rv,2)];
end

function [B,Du,Dv]=basisMatrices(model,xy)
np=size(xy,1); nn=size(model.nodes0,1);
B=zeros(np,nn); Du=B; Dv=B;
for k=1:np
    x=xy(k,1); y=xy(k,2);
    if model.type=="lagrange"
        [Lx,dLx]=lagrangeBasis(x,model.xNodes);
        [Ly,dLy]=lagrangeBasis(y,model.yNodes);
        B(k,:)=kron(Ly,Lx); Du(k,:)=kron(Ly,dLx); Dv(k,:)=kron(dLy,Lx);
    else
        e=findQ8Element(model,x); bb=elementBounds(model,e);
        xi=2*(x-mean(bb(1,:)))/diff(bb(1,:));
        eta=2*(y-mean(bb(2,:)))/diff(bb(2,:));
        [N,Nx,Ny]=q8Shape(xi,eta); en=model.elements(e,:);
        B(k,en)=N; Du(k,en)=2/diff(bb(1,:))*Nx; Dv(k,en)=2/diff(bb(2,:))*Ny;
    end
end
end

function [ELu,ELv,ERu,ERv]=edgeDerivativeMatrices(model)
gp=[-sqrt(3/5),0,sqrt(3/5)];
nedge=size(model.elements,1)-1;
ELu=zeros(3*nedge,size(model.nodes0,1)); ELv=ELu; ERu=ELu; ERv=ELu;
k=0;
for e=1:nedge
    bl=elementBounds(model,e); br=elementBounds(model,e+1);
    for eta=gp
        k=k+1;
        [~,Nx,Ny]=q8Shape(1,eta); en=model.elements(e,:);
        ELu(k,en)=2/diff(bl(1,:))*Nx; ELv(k,en)=2/diff(bl(2,:))*Ny;
        [~,Nx,Ny]=q8Shape(-1,eta); en=model.elements(e+1,:);
        ERu(k,en)=2/diff(br(1,:))*Nx; ERv(k,en)=2/diff(br(2,:))*Ny;
    end
end
end

function pts=commonMetricPoints(xlim,ylim)
% 3x2公共子区域，每个子区域3x3 Gauss点，共54点。
% X方向的两条分界线与三个Q8单元的公共边对齐。
xb=linspace(xlim(1),xlim(2),4); yb=linspace(ylim(1),ylim(2),3);
gp=[-sqrt(3/5),0,sqrt(3/5)]; pts=zeros(54,2); k=0;
for i=1:numel(xb)-1
    for j=1:numel(yb)-1
        for a=gp
            for b=gp
                k=k+1;
                pts(k,:)=[mean(xb(i:i+1))+diff(xb(i:i+1))*a/2, ...
                          mean(yb(j:j+1))+diff(yb(j:j+1))*b/2];
            end
        end
    end
end
end

function R=framesFromTangents(ru,rv)
% 假设IMU的X、Y轴与薄膜材料u、v方向一致，Z轴朝表面正侧。
% 用r_u和r_v的叉积建立正交右手局部坐标系，不直接将非正交切向量当旋转矩阵。
t1=ru./max(vecnorm(ru,2,2),1e-12);
n=cross(ru,rv,2); n=n./max(vecnorm(n,2,2),1e-12);
t2=cross(n,t1,2);
R=zeros(3,3,size(ru,1));
for k=1:size(ru,1)
    R(:,:,k)=[t1(k,:).',t2(k,:).',n(k,:).'];
end
end

function n=normalFromFrames(R)
n=reshape(R(:,3,:),3,[]).';
end

function body=predictBodyDirections(R,world)
body=zeros(size(R,3),3);
for k=1:size(R,3)
    body(k,:)=(R(:,:,k).'*world(:)).';
end
end

function bb=elementBounds(model,e)
nx=size(model.elements,1); x0=model.bounds(1,1); x1=model.bounds(1,2);
y0=model.bounds(2,1); y1=model.bounds(2,2);
bb=[x0+(e-1)*(x1-x0)/nx,x0+e*(x1-x0)/nx; y0,y1];
end



function e=findQ8Element(model,x)
nx=size(model.elements,1); x0=model.bounds(1,1); x1=model.bounds(1,2);
e=min(nx,max(1,floor((x-x0)/(x1-x0)*nx)+1));
end

function [L,dL]=lagrangeBasis(x,xn)
n=numel(xn); L=ones(1,n); dL=zeros(1,n);
for i=1:n
    for j=1:n
        if j~=i, L(i)=L(i)*(x-xn(j))/(xn(i)-xn(j)); end
    end
    for m=1:n
        if m==i, continue; end
        term=1/(xn(i)-xn(m));
        for j=1:n
            if j~=i && j~=m
                term=term*(x-xn(j))/(xn(i)-xn(j));
            end
        end
        dL(i)=dL(i)+term;
    end
end
end

function [N,Nx,Ny]=q8Shape(x,y)
N=[-.25*(1-x)*(1-y)*(1+x+y), ...
   -.25*(1+x)*(1-y)*(1-x+y), ...
   -.25*(1+x)*(1+y)*(1-x-y), ...
   -.25*(1-x)*(1+y)*(1+x-y), ...
    .5*(1-x^2)*(1-y), ...
    .5*(1+x)*(1-y^2), ...
    .5*(1-x^2)*(1+y), ...
    .5*(1-x)*(1-y^2)];
Nx=[.25*(1-y)*(2*x+y), .25*(1-y)*(2*x-y), ...
    .25*(1+y)*(2*x+y), .25*(1+y)*(2*x-y), ...
    -x*(1-y), .5*(1-y^2), -x*(1+y), -.5*(1-y^2)];
Ny=[.25*(1-x)*(x+2*y), .25*(1+x)*(2*y-x), ...
    .25*(1+x)*(x+2*y), .25*(1-x)*(2*y-x), ...
    -.5*(1-x^2), -(1+x)*y, .5*(1-x^2), -(1-x)*y];
end

function pts=evaluateModelAtPoints(model,nodes,xy)
[B,~,~]=basisMatrices(model,xy); pts=B*nodes;
end

function R=predictFrames(model,nodes,xy)
[~,Du,Dv]=basisMatrices(model,xy); R=framesFromTangents(Du*nodes,Dv*nodes);
end

function out=evaluateModelGrid(model,nodes,xlim,ylim,nx,ny)
% U,V是初始材料坐标；X,Y,Z必须全部使用重构后的物理三维坐标。
[U,V]=ndgrid(linspace(xlim(1),xlim(2),nx),linspace(ylim(1),ylim(2),ny));
P=evaluateModelAtPoints(model,nodes,[U(:),V(:)]);
out=struct('U',U,'V',V,'X',reshape(P(:,1),size(U)), ...
    'Y',reshape(P(:,2),size(U)),'Z',reshape(P(:,3),size(U)));
end

function [e,angles]=angularRMSE(a,b)
% 无数据或退化向量用NaN，不把无效测量当成零误差。
angles=nan(size(a,1),1);
na=vecnorm(a,2,2); nb=vecnorm(b,2,2);
good=all(isfinite(a),2)&all(isfinite(b),2)&na>1e-10&nb>1e-10;
if any(good)
    d=sum(a(good,:).*b(good,:),2)./(na(good).*nb(good));
    angles(good)=acosd(max(-1,min(1,d)));
    e=sqrt(mean(angles(good).^2));
else
    e=NaN;
end
end

function R=frames2015(res,xy)
[~,gx,gy]=height2015AtPoints(res,xy);
R=framesFromTangents([ones(size(gx)),zeros(size(gx)),gx], ...
    [zeros(size(gy)),ones(size(gy)),gy]);
end

function result=reconstructBspline2015(sensorX,sensorY,normalMap,opts)
% 保留法向量->高度梯度、双二次B样条联立求解。
% 显式使用实际测点坐标和共同参考区域，支持Y坐标降序，仅P21的高度为零。
M=numel(sensorX); N=numel(sensorY);
domain=opts.domainXY;
x0=domain(1,1); x1=domain(1,2);
y0=domain(2,1); y1=domain(2,2);
nCx=4;nCy=3;px=2;py=2;
kx=openUniformKnots(nCx,px);ky=openUniformKnots(nCy,py);
A=zeros(2*M*N,nCx*nCy);b=zeros(2*M*N,1);row=0;
for j=1:N
    for i=1:M
        n=reshape(normalMap(i,j,:),3,1);
        if abs(n(3))<opts.nzMin,error('IMU法向量nz过小。');end
        gx=-n(1)/n(3);gy=-n(2)/n(3);
        u=(sensorX(i)-x0)/(x1-x0);
        v=(sensorY(j)-y0)/(y1-y0);
        [Bx,dBx]=bsplineBasisAndDerivative(u,nCx,px,kx);
        [By,dBy]=bsplineBasisAndDerivative(v,nCy,py,ky);
        row=row+1;A(row,:)=sqrt(opts.weights(i,j))*kron(By,dBx/(x1-x0));b(row)=sqrt(opts.weights(i,j))*gx;
        row=row+1;A(row,:)=sqrt(opts.weights(i,j))*kron(dBy/(y1-y0),Bx);b(row)=sqrt(opts.weights(i,j))*gy;
    end
end
% 开放节点矢量在左下角仅首个基函数为1。
fixed=1;
free=2:nCx*nCy;
observationRank=rank(A(:,free))+numel(fixed);
if observationRank<nCx*nCy
    warning('2015观测与原点矩阵不满列秩：%d/%d。',observationRank,nCx*nCy);
end
if opts.lambda>0
    R=[kron(eye(nCy),diff(eye(nCx),2,1));kron(diff(eye(nCy),2,1),eye(nCx))];
    A=[A;sqrt(opts.lambda)*R];b=[b;zeros(size(R,1),1)];
end
c=zeros(nCx*nCy,1);
c(free)=A(:,free)\b;
C=reshape(c,nCx,nCy);
xv=linspace(x0,x1,opts.evalGrid(1));
yv=linspace(y0,y1,opts.evalGrid(2));
[X,Y]=ndgrid(xv,yv);Z=zeros(size(X));dZdx=Z;dZdy=Z;
for k=1:numel(X)
    u=(X(k)-x0)/(x1-x0);v=(Y(k)-y0)/(y1-y0);
    [Bx,dBx]=bsplineBasisAndDerivative(u,nCx,px,kx);
    [By,dBy]=bsplineBasisAndDerivative(v,nCy,py,ky);
    Z(k)=Bx*C*By.';dZdx(k)=dBx*C*By.'/(x1-x0);dZdy(k)=Bx*C*dBy.'/(y1-y0);
end
[Xs,Ys]=ndgrid(sensorX,sensorY);
Zs=zeros(M,N);
for j=1:N
    for i=1:M
        u=(Xs(i,j)-x0)/(x1-x0);v=(Ys(i,j)-y0)/(y1-y0);
        Bx=bsplineBasisAndDerivative(u,nCx,px,kx);
        By=bsplineBasisAndDerivative(v,nCy,py,ky);
        Zs(i,j)=Bx*C*By.';
    end
end
result=struct('X',X,'Y',Y,'Z',Z,'dZdx',dZdx,'dZdy',dZdy, ...
    'Zsensor',Zs,'sensorX',sensorX,'sensorY',sensorY,'domainXY',domain, ...
    'controlZ',C,'knotsX',kx,'knotsY',ky,'degreeX',px,'degreeY',py, ...
    'observationRank',observationRank,'controlCount',nCx*nCy);
end

function [z,gx,gy]=height2015AtPoints(res,xy)
% 在指定材料坐标直接评价B样条及解析梯度，不用绘图网格近似。
xlim=res.domainXY(1,:); ylim=res.domainXY(2,:);
[nCx,nCy]=size(res.controlZ);
z=zeros(size(xy,1),1); gx=z; gy=z;
for i=1:size(xy,1)
    u=(xy(i,1)-xlim(1))/diff(xlim);
    v=(xy(i,2)-ylim(1))/diff(ylim);
    [Bx,dBx]=bsplineBasisAndDerivative(u,nCx,res.degreeX,res.knotsX);
    [By,dBy]=bsplineBasisAndDerivative(v,nCy,res.degreeY,res.knotsY);
    z(i)=Bx*res.controlZ*By.';
    gx(i)=dBx*res.controlZ*By.'/diff(xlim);
    gy(i)=Bx*res.controlZ*dBy.'/diff(ylim);
end
end

function knots=openUniformKnots(nCtrl,p)
nInt=nCtrl-p-1;
if nInt>0, interior=(1:nInt)/(nInt+1);else,interior=[];end
knots=[zeros(1,p+1),interior,ones(1,p+1)];
end

function [B,dB]=bsplineBasisAndDerivative(u,nCtrl,p,knots)
u=min(1,max(0,u));
B=bsplineBasisOnly(u,nCtrl,p,knots);
dB=zeros(1,nCtrl);
if p==0, return; end
L=bsplineBasisOnly(u,nCtrl+1,p-1,knots);
for i=1:nCtrl
    a=knots(i+p)-knots(i);
    b=knots(i+p+1)-knots(i+1);
    if a>0, dB(i)=dB(i)+p*L(i)/a; end
    if b>0, dB(i)=dB(i)-p*L(i+1)/b; end
end
end

function B=bsplineBasisOnly(u,nCtrl,p,knots)
N=zeros(1,numel(knots)-1);
if u==knots(end)
    % 右端点取最后一个非零区间的左极限，低阶基函数也适用。
    N(find(diff(knots)>0,1,'last'))=1;
else
    for k=1:numel(N),N(k)=double(u>=knots(k)&&u<knots(k+1));end
end
for d=1:p
    nNext=numel(knots)-d-1;Nd=zeros(1,nNext);
    for k=1:nNext
        ld=knots(k+d)-knots(k);rd=knots(k+d+1)-knots(k+1);
        if ld>0,left=(u-knots(k))/ld*N(k);else,left=0;end
        if rd>0,right=(knots(k+d+1)-u)/rd*N(k+1);else,right=0;end
        Nd(k)=left+right;
    end
    N=Nd;
end
B=N(1:nCtrl);
end

function [summary,points]=evaluateIndependentTruth(cfg,pred,method)
% 实测坐标必须与预测具有相同世界轴方向、长度单位及材料点编号。
% 不允许拟合旋转或尺度，也不将实测坐标反馈给重构。
T=readtable(cfg.truthFile,'VariableNamingRule','preserve','TextType','string');
names={'PointID','X_mm','Y_mm','Z_mm'};
assert(all(ismember(names,T.Properties.VariableNames)), ...
    '实测评价文件必须含 PointID,X_mm,Y_mm,Z_mm 四列。');
id=str2double(string(T.PointID));
n=height(pred);
assert(height(T)==n && all(isfinite(id)) && isequal(sort(id(:)),(1:n).'), ...
    '实测评价文件须包含全部25个不重复的PointID（1~25）。');
[~,order]=ismember(pred.PointID,id);
truth=[str2double(string(T.X_mm)),str2double(string(T.Y_mm)),str2double(string(T.Z_mm))];
truth=truth(order,:);
assert(all(isfinite(truth(:))),'实测坐标必须全部为有限数值（mm）。');
% 若评价文件保留了材料参考坐标列，逐点核对PointID映射，防止红点顺序错配。
if all(ismember({'ReferenceX_mm','ReferenceY_mm'},T.Properties.VariableNames))
    refXY=[str2double(string(T.ReferenceX_mm)),str2double(string(T.ReferenceY_mm))];
    refXY=refXY(order,:);
    expectedXY=10*[pred.ReferenceX_cm,pred.ReferenceY_cm];
    assert(all(isfinite(refXY(:))) && max(abs(refXY-expectedXY),[],'all')<0.1, ...
        'eval_truth.csv中的PointID与ReferenceX_mm/ReferenceY_mm不匹配，请按模板核对25个红点编号。');
end
P={10*[pred.X2015_cm,pred.Y2015_cm,pred.Z2015_cm], ...
   10*[pred.X2022_cm,pred.Y2022_cm,pred.Z2022_cm], ...
   10*[pred.XQ8_cm,pred.YQ8_cm,pred.ZQ8_cm]};
used=true(n,1);
switch cfg.truthAlignment
    case "relative"
        j=find(pred.PointID==cfg.truthRefPointID);
        assert(isscalar(j),'无效的相对评价参考点编号。');
        anchorRefXY=[pred.ReferenceX_cm(j),pred.ReferenceY_cm(j)];
        assert(norm(anchorRefXY-cfg.anchorXY_cm)<1e-10, ...
            '相对评价参考点必须与坐标原点P21一致；当前PointID=%d并非锚点。',cfg.truthRefPointID);
        truth=truth-truth(j,:);
        for k=1:3, P{k}=P{k}-P{k}(j,:); end
        used(j)=false; % 对齐点本身误差恒为零，不纳入统计。
    case "absolute"
        assert(cfg.anchorIsPhysical, ...
            '绝对坐标评价要求已确认物理锚点及统一实测坐标系。');
    otherwise
        error('cfg.truthAlignment只能为relative或absolute。');
end
points=table(pred.PointID,10*pred.ReferenceX_cm,10*pred.ReferenceY_cm,used, ...
    truth(:,1),truth(:,2),truth(:,3), ...
    'VariableNames',{'PointID','ReferenceX_mm','ReferenceY_mm','UsedForRMSE', ...
    'TruthX_mm','TruthY_mm','TruthZ_mm'});
rmseZ=zeros(3,1); rmseXY=rmseZ; rmseXYZ=rmseZ; maxXYZ=rmseZ;
suffix={'2015','2022','Q8'};
for k=1:3
    err=P{k}-truth;
    rmseZ(k)=sqrt(mean(err(used,3).^2));
    rmseXY(k)=sqrt(mean(sum(err(used,1:2).^2,2)));
    rmseXYZ(k)=sqrt(mean(sum(err(used,:).^2,2)));
    maxXYZ(k)=max(vecnorm(err(used,:),2,2));
    points.(['dX_' suffix{k} '_mm'])=err(:,1);
    points.(['dY_' suffix{k} '_mm'])=err(:,2);
    points.(['dZ_' suffix{k} '_mm'])=err(:,3);
    points.(['Error3D_' suffix{k} '_mm'])=vecnorm(err,2,2);
end
summary=table(method,repmat(cfg.truthAlignment,3,1),repmat(sum(used),3,1), ...
    rmseZ,rmseXY,rmseXYZ,maxXYZ,'VariableNames', ...
    {'Method','Alignment','EvaluationCount','Z_RMSE_mm','XY_RMSE_mm','XYZ_RMSE_mm','MaxXYZ_mm'});
end
