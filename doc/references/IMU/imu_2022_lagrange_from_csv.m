function output = imu_2022_lagrange_from_csv(targetCsv)
% IMU_2022_LAGRANGE_FROM_CSV  八路真实IMU + 2015参考B样条 + 2022 Lagrange不可伸长重构
%
% 用法（把本文件和 data_0.csv、后续 data_1.csv 等放在同一目录）：
%   imu_2022_lagrange_from_csv                  % 自动依数字顺序处理 data_1.csv、data_2.csv ...
%   imu_2022_lagrange_from_csv('data_3.csv')    % 单独重构 data_3
%   out = imu_2022_lagrange_from_csv('data_3.csv');
%
% data_0.csv 只用于建立【固定初始参考曲面】。首次运行保存
% 2022_reference_data_0.mat；后续运行自动加载它，不重新估计基准。
% 若确实更换了初始状态/IMU位置/插值阶次，请删掉参考MAT后重建。
%
% 注意：本程序实现论文2022的二维Lagrange曲面、曲线长度积分守恒、
% 切向量内积守恒和LM最小二乘，但将论文的光学测角方程改为IMU法向约束。
% 因而是【基于2022年论文并适配IMU的实现】，不是原文原样复现。
% 8个IMU不足以唯一恢复任意复杂形状；增加弱先验/固定一个锚点以稳定解。
% 未提供三维形状真值，不能输出相对真实曲面的三维重构RMSE。
%
% 单位：cm。参考高度以50号IMU为零；输出空间坐标系相对该锚点。
% 需要MATLAB R2018b或更高版本；不依赖优化工具箱和其他.m文件。

if nargin < 1, targetCsv = ''; end
baseDir = fileparts(mfilename('fullpath'));
cfg = defaultConfig(baseDir);

% 第一次用data_0建立的参考文件优先保存、以后原样复用。
if isfile(cfg.referenceMat) && ~cfg.forceRebuildReference
    tmp = load(cfg.referenceMat,'ref');
    if ~isfield(tmp,'ref') || ~isfield(tmp.ref,'model')
        error('参考MAT缺少ref.model，请删除损坏文件后重建。');
    end
    ref = tmp.ref;
    fprintf('已加载固定参考面：%s\n',cfg.referenceMat);
    if any(abs(ref.domain(:)-cfg.domain(:))>1e-10) || ...
            ref.Nu~=cfg.Nu || ref.Nv~=cfg.Nv
        error('参考MAT与当前节点或区域设置不一致。请删除旧参考MAT后重建。');
    end
else
    fprintf('\n[阶段1] 读取 data_0，建立固定初始参考曲面。\n');
    q0 = readCsvMeanQuaternions(cfg.referenceCsv,cfg.ids);
    n0 = normalsFromQuaternion(q0);
    bs = fit2015Biquadratic(n0,cfg);
    ref = createReference(q0,n0,bs,cfg);
    save(cfg.referenceMat,'ref','-v7.3');
    fprintf('已保存固定参考MAT：%s\n',cfg.referenceMat);
    fprintf('B样条->Lagrange近似：初始高度RMS %.4f cm（这是两种表示的近似差异）。\n', ...
        ref.bsplineToLagrangeRms_cm);
    fprintf('初始实测法向的拟合偏差：B样条RMSE %.2f°；Lagrange RMSE %.2f°，最大 %.2f°。\n', ...
        ref.bsplineNormalRMSE_deg,ref.referenceNormalRMSE_deg,ref.referenceNormalMax_deg);
    if ref.referenceNormalMax_deg > 3
        warning('初始参考曲面与部分IMU实测法向存在较大模型偏差；绝对形状须用独立测量校验。');
    end
    plotInitialReference(ref,cfg);
end

% 用数据0测试「无相对变形」，所有约束应严格回到原始参考形状。
if cfg.runSelfTest
    checkReferenceSelfTest(ref,cfg);
end

paths = getTargets(targetCsv,baseDir,cfg);
output = cell(numel(paths),1);
if isempty(paths)
    fprintf('\n暂时只找到data_0.csv：已完成初始参考面建立。\n');
    fprintf('把data_1.csv、data_2.csv...放在同一文件夹，再直接运行本函数。\n');
    fprintf('也可以运行 imu_2022_lagrange_from_csv(''data_1.csv'')。\n');
    output = ref;
    return;
end

Qwarm = ref.Q0;
for k = 1:numel(paths)
    path = paths{k};
    [~,name,~] = fileparts(path);
    fprintf('\n[阶段2] 重构 %s（固定参考：data_0）。\n',name);
    qNow = readCsvMeanQuaternions(path,cfg.ids);
    % 将每只IMU从data0到当前帧的【世界系相对旋转】施加于其
    % 对应的参考Lagrange模型法向。使data0 -> data0严格返回Q0，
    % 同时消除IMU的固定安装角度偏差：Rnow*R0' * n_model_ref。
    nTarget = relativeTargetNormals(ref,qNow);
    a = acosd(max(-1,min(1,sum(nTarget.*ref.modelN0,2))));
    fprintf('相对初始面IMU法向变化：平均 %.3f°，最大 %.3f°。\n',mean(a),max(a));
    if max(a) > cfg.largeRotationWarn_deg
        warning('相对初始状态角度较大，2022年的小相对变形假设可能不成立。');
    end

    % 传感器法向较大改变时，做多级连续加载，减轻局部极小值问题。
    Q = Qwarm;
    for s = 1:cfg.continuationSteps
        frac = s/cfg.continuationSteps;
        nStep = (1-frac)*ref.modelN0 + frac*nTarget;
        nStep = nStep./sqrt(sum(nStep.^2,2));
        [Q,detail] = solveLagrangeLM(Q,ref,nStep,cfg);
    end
    if ~detail.converged
        warning('%s 求解没有满足严格收敛阈值，请查看约束残差。',name);
    end
    [out,bsNow] = packageResult(Q,ref,nTarget,qNow,detail,path,cfg);
    out.filename = name;
    out.refFile = cfg.referenceMat;
    matPath = fullfile(baseDir,['2022_' name '.mat']);
    save(matPath,'out','-v7.3');
    plotComparison(out,ref,bsNow,cfg,fullfile(baseDir,['2022_' name '_comparison.png']));
    fprintf('法向拟合RMSE %.4f°；材料线长度相对RMS %.4f%%；最大长度误差 %.4f%%。\n', ...
        out.metrics.normalRMSE_deg,out.metrics.edgeRelativeRMS_pct, ...
        out.metrics.edgeRelativeMax_pct);
    fprintf('相对初始面最大点位移 %.3f cm（相对50号IMU锚点，不是实测误差）。\n', ...
        out.metrics.maxDisplacement_cm);
    fprintf('已保存 %s 及其comparison.png。\n',matPath);
    output{k} = out;
    Qwarm = Q;
end
if numel(output)==1, output=output{1}; end
end

%% ============================= 配置 =============================
function cfg = defaultConfig(baseDir)
cfg.baseDir = baseDir;
cfg.referenceCsv = fullfile(baseDir,'data_0.csv');
cfg.referenceMat = fullfile(baseDir,'2022_reference_data_0.mat');
cfg.forceRebuildReference = false;
cfg.runSelfTest = true;

cfg.panelSize_cm = [90 61];
cfg.ids = arrayfun(@(x)sprintf('%02d',x),50:57,'UniformOutput',false);
cfg.sensorU = [15;35;55;75;15;35;55;75];
cfg.sensorV = [21;21;21;21;41;41;41;41];
cfg.dx = 20; cfg.dy = 20;
% 8个法向采样单元的覆盖域：80x40cm；不假装覆盖到90x61cm全膜边缘。
cfg.domain = [5 85;11 51];
cfg.Nu = 4; cfg.Nv = 3;     % Lagrange控制点：4x3，共36个XYZ未知量
cfg.gridNu = 5; cfg.gridNv = 3;  % 不可伸长约束网格
cfg.gaussOrder = 3;             % 每段材料线使用3点Gauss积分
cfg.outputNx = 121; cfg.outputNy = 71;

cfg.normalWeight = 3.0;   % 8个IMU: 2个切向正交方程/个
cfg.lengthWeight = 8.0;   % 材料U/V长度守恒：归一化为相对长度偏差
cfg.shearWeight = 4.0;    % 参考切向内积守恒
cfg.anchorWeight = 80;    % 固定50号IMU位置（确定平移规范自由度）
cfg.priorWeight = 0.02;   % 弱的相对参考曲面先验，防止少量IMU时非唯一解发散
cfg.yawWeight = 0.03;     % 弱的绕法向转动规范约束；并不表示IMU51实际固定
cfg.positionScale_cm = 20;
cfg.continuationSteps = 4;
cfg.largeRotationWarn_deg = 20;
cfg.maxIter = 90;
cfg.gradientTol = 1e-10;
cfg.stepTol = 1e-8;
cfg.maxLMmu = 1e12;
cfg.jpegResolution = 220;
end

%% =========================== 读取实测CSV =========================
function qMean = readCsvMeanQuaternions(csvPath,ids)
% 不用readtable自动推测列：本类CSV头为31列，数据尾部另有空的第32列。
% 手动逐行锁定第2、第28-31列；支持COM1251 / COM12_9600_51。
if ~isfile(csvPath), error('找不到CSV：%s',csvPath); end
fid = fopen(csvPath,'r','n','UTF-8');
if fid<0, error('无法打开CSV：%s',csvPath); end
cleaner=onCleanup(@()fclose(fid)); %#ok<NASGU>
fgetl(fid); % UTF-8 BOM仅出现在表头，整行略过
rows = cell(numel(ids),1);
for i=1:numel(ids), rows{i}=zeros(0,4); end
numBad=0; numTotal=0;
while true
    line=fgetl(fid);
    if ~ischar(line), break; end
    if isempty(strtrim(line)), continue; end
    numTotal=numTotal+1;
    c=strsplit(line,',','CollapseDelimiters',false);
    if numel(c)<31, numBad=numBad+1; continue; end
    idMatch=regexp(strtrim(c{2}),'(\d{2})\s*$','tokens','once');
    if isempty(idMatch), numBad=numBad+1; continue; end
    idx=find(strcmp(ids,idMatch{1}),1);
    if isempty(idx), continue; end
    q=str2double(strtrim(c(28:31)));
    if numel(q)~=4 || any(~isfinite(q)) || norm(q)<1e-8
        numBad=numBad+1; continue;
    end
    rows{idx}(end+1,:)=q(:).'; %#ok<AGROW>
end
qMean=zeros(numel(ids),4);
for i=1:numel(ids)
    A=rows{i};
    if isempty(A), error('CSV %s 中缺少IMU %s 的有效四元数。',csvPath,ids{i}); end
    A=A./sqrt(sum(A.^2,2));
    [V,D]=eig(A.'*A); [~,idx]=max(real(diag(D)));
    qMean(i,:)=real(V(:,idx).');
    if qMean(i,1)<0, qMean(i,:)=-qMean(i,:); end
    qMean(i,:)=qMean(i,:)/norm(qMean(i,:));
    fprintf('  IMU %s: %3d 条有效记录。\n',ids{i},size(A,1));
end
if numBad>0, warning('%s：跳过%d行格式异常记录（共%d行）。',csvPath,numBad,numTotal); end
end

function n = normalsFromQuaternion(q)
n=zeros(size(q,1),3);
for i=1:size(q,1)
    R=quatToRotm(q(i,:));
    n(i,:)=(R*[0;0;1]).';
end
end

function R=quatToRotm(q)
% 与用户原B样条程序一致：第28-31列[w x y z]、bodyToWorld。
q=q(:).'/norm(q);
w=q(1);x=q(2);y=q(3);z=q(4);
R=[1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w); ...
   2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w); ...
   2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)];
end

function nTarget=relativeTargetNormals(ref,qNow)
nTarget=zeros(size(ref.modelN0));
for i=1:size(qNow,1)
    R0=quatToRotm(ref.q0(i,:));
    R1=quatToRotm(qNow(i,:));
    n=(R1*R0.')*ref.modelN0(i,:).';
    nTarget(i,:)=n.'/norm(n);
end
end

%% =========================== 2015初始B样条 =======================
function bs = fit2015Biquadratic(normals,cfg)
% 均匀双二次B样条：4x2个法向采样中心 -> 2x1个2x2单元patch。
% 全局控制高度为4x3，面片拼接C1；对坡度实施最小二乘，并固定IMU50高度=0。
% 这是自包含的2015高度曲面方程，不依赖外部reconstruct_bspline_*.m。
if any(normals(:,3)<0.1)
    error('出现法向n_z<0.1，当前高度图假设不适用。');
end
[P,Pu,Pv]=bsplineDesign(cfg.sensorU,cfg.sensorV,cfg);
nC=size(P,2); nS=numel(cfg.sensorU);
A=zeros(2*nS+1,nC); b=zeros(2*nS+1,1);
for i=1:nS
    A(2*i-1,:)=cfg.dx*Pu(i,:);
    A(2*i,:)  =cfg.dy*Pv(i,:);
    b(2*i-1)=cfg.dx*(-normals(i,1)/normals(i,3));
    b(2*i)  =cfg.dy*(-normals(i,2)/normals(i,3));
end
A(end,:)=20*P(1,:); b(end)=0;
h=A\b;
if rank(A) < numel(h)
    warning('初始B样条拟合矩阵秩不足，初始参考面可能不稳定。');
end
bs.h=h;
bs.controlSize=[4,3];
bs.rmsSlope=sqrt(mean((A(1:end-1,:)*h-b(1:end-1)).^2));
end

function [B,Bu,Bv] = bsplineDesign(u,v,cfg)
% 此处使用单位为cm的实际坐标。每个patch跨2个20cm单元。
u=u(:);v=v(:);N=numel(u);
if numel(v)~=N, error('U,V输入维度不一致。'); end
B=zeros(N,12);Bu=zeros(N,12);Bv=zeros(N,12);
for k=1:N
    tx=(u(k)-cfg.domain(1,1))/cfg.dx;
    ty=(v(k)-cfg.domain(2,1))/cfg.dy;
    px=max(0,min(1,floor(tx/2))); % 2 patches in U
    py=0;                       % 1 patch in V
    if abs(tx-4)<1e-10, px=1; end
    tu=tx-2*px;tv=ty-2*py;
    if min([tu,tv]) < -1e-8 || max([tu,tv])>2+1e-8
        error('B样条采样点越界：U=%.3f,V=%.3f；重构仅限80x40cm域。',u(k),v(k));
    end
    [bu,du]=quadraticLocal(tu);
    [bv,dv]=quadraticLocal(tv);
    for j=1:3
        for i=1:3
            ix=px+i;iy=py+j;
            hidx=sub2ind([4 3],ix,iy);
            B(k,hidx) =bu(i)*bv(j);
            Bu(k,hidx)=du(i)*bv(j)/cfg.dx;
            Bv(k,hidx)=bu(i)*dv(j)/cfg.dy;
        end
    end
end
end

function [b,d] = quadraticLocal(t)
b=[0.5-0.5*t+t^2/8, 0.5+0.5*t-t^2/4, t^2/8];
d=[-0.5+t/4,0.5-t/2,t/4];
end

function [Z,Zx,Zy]=evalBspline(bs,U,V,cfg)
[B,Du,Dv]=bsplineDesign(U(:),V(:),cfg);
Z=reshape(B*bs.h,size(U));
Zx=reshape(Du*bs.h,size(U));
Zy=reshape(Dv*bs.h,size(U));
end

%% ======================= 2022 Lagrange参考面 =======================
function ref = createReference(q0,n0,bs,cfg)
ref.domain=cfg.domain; ref.panelSize_cm=cfg.panelSize_cm;
ref.q0=q0;ref.sensorMeasuredN0=n0; ref.bs=bs;
ref.sensorU=cfg.sensorU;ref.sensorV=cfg.sensorV;
ref.Nu=cfg.Nu;ref.Nv=cfg.Nv;
ref.nodesU=linspace(cfg.domain(1,1),cfg.domain(1,2),cfg.Nu);
ref.nodesV=linspace(cfg.domain(2,1),cfg.domain(2,2),cfg.Nv);
[U,V]=ndgrid(ref.nodesU,ref.nodesV);
Z=evalBspline(bs,U,V,cfg);
ref.Q0=[U(:),V(:),Z(:)]; % 真正的3D Lagrange插值节点
ref.model=makeConstraintModel(ref,cfg);
[~,ru,rv]=evalLagrange(ref.Q0,cfg.sensorU,cfg.sensorV,ref);
n0_model=cross(ru,rv,2);
n0_model=n0_model./sqrt(sum(n0_model.^2,2));
ref.modelN0=n0_model;
rawMisfit=acosd(max(-1,min(1,sum(n0.*n0_model,2))));
ref.referenceNormalMismatch_deg=rawMisfit;
ref.referenceNormalRMSE_deg=sqrt(mean(rawMisfit.^2));
ref.referenceNormalMax_deg=max(rawMisfit);
[~,p0,q0grad]=evalBspline(bs,cfg.sensorU,cfg.sensorV,cfg);
nBs=[-p0(:),-q0grad(:),ones(numel(p0),1)];
nBs=nBs./sqrt(sum(nBs.^2,2));
bsError=acosd(max(-1,min(1,sum(n0.*nBs,2))));
ref.bsplineNormalRMSE_deg=sqrt(mean(bsError.^2));

[Ug,Vg]=ndgrid(linspace(cfg.domain(1,1),cfg.domain(1,2),cfg.outputNx), ...
    linspace(cfg.domain(2,1),cfg.domain(2,2),cfg.outputNy));
Zb=evalBspline(bs,Ug,Vg,cfg);
Rl=evalLagrange(ref.Q0,Ug(:),Vg(:),ref);
ref.bsplineToLagrangeRms_cm=sqrt(mean((Rl(:,3)-Zb(:)).^2));
ref.bsplineToLagrangeMax_cm=max(abs(Rl(:,3)-Zb(:)));
end

function model = makeConstraintModel(ref,cfg)
Q0=ref.Q0;
model.Nc=size(Q0,1);
[model.Psensor,model.Dus,model.Dvs] = ...
    lagrangeDesign(ref.sensorU,ref.sensorV,ref);
[model.Panchor,~,~]=lagrangeDesign(ref.sensorU(1),ref.sensorV(1),ref);
[model.Pyaw,~,~]=lagrangeDesign(ref.sensorU(2),ref.sensorV(2),ref);
model.anchorXYZ=model.Panchor*Q0;
model.yawReference=(model.Pyaw-model.Panchor)*Q0(:,2);

uGrid=linspace(ref.domain(1,1),ref.domain(1,2),cfg.gridNu);
vGrid=linspace(ref.domain(2,1),ref.domain(2,2),cfg.gridNv);
[UD,VD]=ndgrid(uGrid,vGrid);
[~,model.dotDu,model.dotDv]=lagrangeDesign(UD(:),VD(:),ref);

% 构造2022原文式(13)(14)的材料线积分：3点Gauss-Legendre。
if cfg.gaussOrder~=3, error('目前只实现3点Gauss积分。'); end
gaussX=[-sqrt(3/5),0,sqrt(3/5)];
gaussW=[5/9,8/9,5/9];
UlineU=[];VlineU=[];wU=[]; segU=[]; nSegU=0;
for j=1:numel(vGrid)
    for i=1:numel(uGrid)-1
        nSegU=nSegU+1;
        for g=1:numel(gaussX)
            UlineU(end+1,1)=(uGrid(i)+uGrid(i+1))/2 + (uGrid(i+1)-uGrid(i))/2*gaussX(g); %#ok<AGROW>
            VlineU(end+1,1)=vGrid(j); %#ok<AGROW>
            wU(end+1,1)=(uGrid(i+1)-uGrid(i))/2*gaussW(g); %#ok<AGROW>
            segU(end+1,1)=nSegU; %#ok<AGROW>
        end
    end
end
UlineV=[];VlineV=[];wV=[]; segV=[]; nSegV=0;
for i=1:numel(uGrid)
    for j=1:numel(vGrid)-1
        nSegV=nSegV+1;
        for g=1:numel(gaussX)
            UlineV(end+1,1)=uGrid(i); %#ok<AGROW>
            VlineV(end+1,1)=(vGrid(j)+vGrid(j+1))/2 + (vGrid(j+1)-vGrid(j))/2*gaussX(g); %#ok<AGROW>
            wV(end+1,1)=(vGrid(j+1)-vGrid(j))/2*gaussW(g); %#ok<AGROW>
            segV(end+1,1)=nSegV; %#ok<AGROW>
        end
    end
end
[~,model.lineDu,~]=lagrangeDesign(UlineU,VlineU,ref);
[~,~,model.lineDv]=lagrangeDesign(UlineV,VlineV,ref);
model.Su=sparse(segU,(1:numel(segU))',1,nSegU,numel(segU));
model.Sv=sparse(segV,(1:numel(segV))',1,nSegV,numel(segV));
model.wU=wU;model.wV=wV;
ru=model.lineDu*Q0;rv=model.lineDv*Q0;
model.lenU0=model.Su*(wU.*sqrt(sum(ru.^2,2)));
model.lenV0=model.Sv*(wV.*sqrt(sum(rv.^2,2)));
ru=model.dotDu*Q0;rv=model.dotDv*Q0;
model.dot0=sum(ru.*rv,2);
model.dotScale=max(1e-8,sqrt(sum(ru.^2,2)).*sqrt(sum(rv.^2,2)));
end

function [P,Du,Dv] = lagrangeDesign(u,v,ref)
u=u(:);v=v(:);
if numel(u)~=numel(v),error('Lagrange: U/V数量不相等。');end
nu=numel(ref.nodesU);nv=numel(ref.nodesV);N=numel(u);
P=zeros(N,nu*nv);Du=P;Dv=P;
for r=1:N
    [lu,dlu] = lagrange1d((u(r)-ref.domain(1,1))/diff(ref.domain(1,:)), ...
        (ref.nodesU-ref.domain(1,1))/diff(ref.domain(1,:)));
    [lv,dlv] = lagrange1d((v(r)-ref.domain(2,1))/diff(ref.domain(2,:)), ...
        (ref.nodesV-ref.domain(2,1))/diff(ref.domain(2,:)));
    P(r,:)=kron(lv,lu);
    Du(r,:)=kron(lv,dlu)/diff(ref.domain(1,:));
    Dv(r,:)=kron(dlv,lu)/diff(ref.domain(2,:));
end
end

function [b,d] = lagrange1d(x,nodes)
% 低阶Lagrange多项式及导数，不依赖符号/插值工具箱。
n=numel(nodes); b=zeros(1,n);d=zeros(1,n);
for i=1:n
    others=nodes([1:i-1,i+1:n]);
    denom=prod(nodes(i)-others);
    b(i)=prod(x-others)/denom;
    acc=0;
    for k=1:numel(others)
        rest=others([1:k-1,k+1:end]);
        acc=acc+prod(x-rest)/denom;
    end
    d(i)=acc;
end
end

function [R,Ru,Rv]=evalLagrange(Q,u,v,ref)
[P,Du,Dv]=lagrangeDesign(u,v,ref);
R=P*Q;
if nargout>1, Ru=Du*Q; Rv=Dv*Q; end
end

%% ============================ 非线性残差/雅可比 =====================
function [r,J,parts] = residualJacobian(q,ref,nTarget,cfg)
% 所有用于最小二乘的量均无量纲。
% 法向：n_meas·ru=0, n_meas·rv=0  (每个IMU两条独立方程)
% 不可伸长：U/V材料线积分长度相对于参考长度之差、切向量内积之差。
% J是解析雅可比；控制点未知量按Q(:)=[全部X;全部Y;全部Z]排列。
Q=reshape(q,[],3);m=ref.model;nc=m.Nc;

ruS=m.Dus*Q; rvS=m.Dvs*Q;
rNu=cfg.normalWeight*sum(ruS.*nTarget,2);
rNv=cfg.normalWeight*sum(rvS.*nTarget,2);

ru=m.lineDu*Q;vr=m.lineDv*Q;
nu=max(sqrt(sum(ru.^2,2)),1e-12);
nv=max(sqrt(sum(vr.^2,2)),1e-12);
Lu=m.Su*(m.wU.*nu);Lv=m.Sv*(m.wV.*nv);
rLu=cfg.lengthWeight*(Lu-m.lenU0)./m.lenU0;
rLv=cfg.lengthWeight*(Lv-m.lenV0)./m.lenV0;

ruD=m.dotDu*Q;rvD=m.dotDv*Q;
dotNow=sum(ruD.*rvD,2);
rShear=cfg.shearWeight*(dotNow-m.dot0)./m.dotScale;

anchor=m.Panchor*Q;
rAnchor=cfg.anchorWeight*(anchor-m.anchorXYZ).'/cfg.positionScale_cm;
rAnchor=rAnchor(:);

rPrior=cfg.priorWeight*(Q(:)-ref.Q0(:))/cfg.positionScale_cm;
rYaw=cfg.yawWeight*((m.Pyaw-m.Panchor)*Q(:,2)-m.yawReference)/cfg.positionScale_cm;
r=[rNu;rNv;rLu;rLv;rShear;rAnchor;rPrior;rYaw];

parts=struct();
parts.normal=sqrt(mean([rNu/cfg.normalWeight;rNv/cfg.normalWeight].^2));
parts.edgeRelative=[(Lu-m.lenU0)./m.lenU0;(Lv-m.lenV0)./m.lenV0];
parts.shear=(dotNow-m.dot0)./m.dotScale;
parts.anchor=norm(anchor-m.anchorXYZ);
if nargout<2, return; end

nS=numel(rNu);nU=numel(rLu);nV=numel(rLv);nD=numel(rShear);
nRows=numel(r);J=zeros(nRows,3*nc);
a=1:nS;b=nS+(1:nS);c=2*nS+(1:nU);
d=2*nS+nU+(1:nV);e=2*nS+nU+nV+(1:nD);
f=2*nS+nU+nV+nD+(1:3);
g=2*nS+nU+nV+nD+3+(1:3*nc);
h=nRows;
for k=1:3
    cols=(k-1)*nc+(1:nc);
    J(a,cols)=cfg.normalWeight*bsxfun(@times,m.Dus,nTarget(:,k));
    J(b,cols)=cfg.normalWeight*bsxfun(@times,m.Dvs,nTarget(:,k));
    dLu=m.Su*bsxfun(@times,m.lineDu,m.wU.*ru(:,k)./nu);
    dLv=m.Sv*bsxfun(@times,m.lineDv,m.wV.*vr(:,k)./nv);
    J(c,cols)=cfg.lengthWeight*bsxfun(@rdivide,dLu,m.lenU0);
    J(d,cols)=cfg.lengthWeight*bsxfun(@rdivide,dLv,m.lenV0);
    dDot=bsxfun(@times,m.dotDu,rvD(:,k))+bsxfun(@times,m.dotDv,ruD(:,k));
    J(e,cols)=cfg.shearWeight*bsxfun(@rdivide,dDot,m.dotScale);
    J(f(k),cols)=cfg.anchorWeight*m.Panchor/cfg.positionScale_cm;
    J(g(cols),cols)=cfg.priorWeight/cfg.positionScale_cm*eye(nc);
end
J(h,nc+(1:nc))=cfg.yawWeight*(m.Pyaw-m.Panchor)/cfg.positionScale_cm;
end

function [Q,detail]=solveLagrangeLM(Qinit,ref,nTarget,cfg)
q=Qinit(:);mu=1e-3;converged=false;accepted=0;
for it=1:cfg.maxIter
    [r,J]=residualJacobian(q,ref,nTarget,cfg);
    cost=0.5*(r.'*r); g=J.'*r;
    if norm(g,inf)<cfg.gradientTol
        converged=true;break;
    end
    diagH=sum(J.^2,1)'; diagH=max(diagH,1e-8);
    H=J.'*J;
    step=-(H+mu*diag(diagH))\g;
    if any(~isfinite(step))
        mu=mu*10; if mu>cfg.maxLMmu,break;end
        continue;
    end
    if norm(step)<cfg.stepTol*(1+norm(q))
        converged=true;break;
    end
    rTrial=residualJacobian(q+step,ref,nTarget,cfg);
    trialCost=0.5*(rTrial.'*rTrial);
    if trialCost < cost
        q=q+step;accepted=accepted+1;
        mu=max(mu/3,1e-12);
        if abs(cost-trialCost)<1e-12*(1+cost)
            converged=true;break;
        end
    else
        mu=mu*8;
        if mu>cfg.maxLMmu,break;end
    end
end
[r,J,parts]=residualJacobian(q,ref,nTarget,cfg);
Q=reshape(q,[],3);
% 去掉固定位置/弱先验后的原始约束观测秩，仅作病态提示。
nCore=2*size(nTarget,1)+numel(ref.model.lenU0)+ ...
      numel(ref.model.lenV0)+numel(ref.model.dot0);
s=svd(J(1:nCore,:));
rankTol=max(size(J))*eps(max(s));
rankPhysical=sum(s>rankTol);
detail=struct('iterations',it,'acceptedSteps',accepted,'converged',converged, ...
    'cost',0.5*(r.'*r),'coreRank',rankPhysical,'unknowns',numel(q), ...
    'parts',parts);
end

function checkReferenceSelfTest(ref,cfg)
% 零形变输入：由参考Lagrange面本身的法向重新合成测量。
% 不把初始弯曲参考面错误地当作平面法向[0 0 1]。
nFromData0=relativeTargetNormals(ref,ref.q0);
assert(max(abs(nFromData0(:)-ref.modelN0(:)))<1e-12, ...
    '同一data_0数据计算的相对旋转没有回到参考法向。');
[r,J]=residualJacobian(ref.Q0(:),ref,nFromData0,cfg);
assert(max(abs(r))<1e-8,'data_0参考面零形变残差不为零，请检查索引/约束。');
% 确认公式的解析雅可比与数值差分一致（防止历史上的维度/符号错误）。
cols=unique([1,ceil(numel(ref.Q0)/2),numel(ref.Q0)]);
epsStep=1e-5;
for k=cols
    qp=ref.Q0(:);qm=qp;
    qp(k)=qp(k)+epsStep;qm(k)=qm(k)-epsStep;
    fd=(residualJacobian(qp,ref,ref.modelN0,cfg)- ...
        residualJacobian(qm,ref,ref.modelN0,cfg))/(2*epsStep);
    mismatch=max(abs(fd-J(:,k)));
    assert(mismatch<1e-4,'解析雅可比数值检查失败（索引%d，误差%.2e）。',k,mismatch);
end
fprintf('参考面自检通过：零形变残差与解析雅可比均正常。\n');
end

%% ============================= 输出与绘图 ============================
function paths=getTargets(targetCsv,baseDir,cfg)
if ~isempty(targetCsv)
    targetCsv=char(targetCsv);
    if ~isfile(targetCsv), targetCsv=fullfile(baseDir,targetCsv);end
    if ~isfile(targetCsv),error('找不到目标数据：%s',targetCsv);end
    paths={targetCsv};return;
end
f=dir(fullfile(baseDir,'data_*.csv'));
paths={};ord=[];
for i=1:numel(f)
    tok=regexp(f(i).name,'^data_(\d+)\.csv$','tokens','once');
    if isempty(tok),continue;end
    no=str2double(tok{1});
    if no==0,continue;end
    paths{end+1,1}=fullfile(baseDir,f(i).name); %#ok<AGROW>
    ord(end+1,1)=no; %#ok<AGROW>
end
[~,idx]=sort(ord); paths=paths(idx);
end

function [out,bsNow]=packageResult(Q,ref,nTarget,qNow,detail,path,cfg)
[U,V]=ndgrid(linspace(ref.domain(1,1),ref.domain(1,2),cfg.outputNx), ...
    linspace(ref.domain(2,1),ref.domain(2,2),cfg.outputNy));
P0=evalLagrange(ref.Q0,U(:),V(:),ref);
P =evalLagrange(Q,U(:),V(:),ref);
Z0=evalBspline(ref.bs,U,V,cfg);

% 2015对照沿用用户原脚本的「绝对四元数 -> 世界系法向 -> B样条」。
% 2022则用data_0相对姿态修正初始几何法向，二者都来自同一组原始IMU，
% 但测量模型的零点处理不同，不能把拟合残差直接当成算法绝对精度。
nAbsolute = normalsFromQuaternion(qNow);
bsNow=fit2015Biquadratic(nAbsolute,cfg);
Z15=evalBspline(bsNow,U,V,cfg);
[~,ruS,rvS]=evalLagrange(Q,ref.sensorU,ref.sensorV,ref);
nFit=cross(ruS,rvS,2);nFit=nFit./sqrt(sum(nFit.^2,2));
errDeg=acosd(max(-1,min(1,sum(nFit.*nTarget,2))));
[~,~,parts]=residualJacobian(Q(:),ref,nTarget,cfg);

out=struct();
out.sourceCsv=path;out.referenceCsv='data_0.csv';
out.referenceMethod='2015_uniform_biquadratic_Bspline';
out.currentMethod='2022_Lagrange_inextensible_IMU_adaptation';
out.materialU_cm=U;out.materialV_cm=V;
out.reference.X_cm=reshape(P0(:,1),size(U));
out.reference.Y_cm=reshape(P0(:,2),size(U));
out.reference.Z_cm=reshape(P0(:,3),size(U));
out.reference.BsplineZ_cm=Z0;
out.current.X_cm=reshape(P(:,1),size(U));
out.current.Y_cm=reshape(P(:,2),size(U));
out.current.Z_cm=reshape(P(:,3),size(U));
out.current.Bspline2015Z_cm=Z15;
out.Q=Q;out.Q0=ref.Q0;
out.imuMeanQuaternions=qNow;
out.imuTargetNormals=nTarget;
out.imuAbsoluteNormals=nAbsolute;
out.imuFittedNormals=nFit;
out.metrics.normalError_deg=errDeg;
out.metrics.normalRMSE_deg=sqrt(mean(errDeg.^2));
out.metrics.edgeRelativeRMS_pct=100*sqrt(mean(parts.edgeRelative.^2));
out.metrics.edgeRelativeMax_pct=100*max(abs(parts.edgeRelative));
out.metrics.shearRMS=sqrt(mean(parts.shear.^2));
out.metrics.maxDisplacement_cm=max(sqrt(sum((P-P0).^2,2)));
out.metrics.solver=detail;
out.metrics.note='无独立三维形状真值，以上是拟合/约束残差，非三维真实重构误差。';
end

function plotInitialReference(ref,cfg)
[U,V]=ndgrid(linspace(ref.domain(1,1),ref.domain(1,2),cfg.outputNx), ...
    linspace(ref.domain(2,1),ref.domain(2,2),cfg.outputNy));
Zb=evalBspline(ref.bs,U,V,cfg);
R=evalLagrange(ref.Q0,U(:),V(:),ref);
Zl=reshape(R(:,3),size(U));
fig=figure('Name','初始参考面：B样条转Lagrange','Color','w','Position',[80 100 1160 500]);
subplot(1,2,1);surf(U,V,Zb,'EdgeColor','none');title('data_0：2015 B样条参考曲面');
formatSurface(ref.domain);subplot(1,2,2);
surf(U,V,Zl,'EdgeColor','none');title('data_0：2022 Lagrange初始参考面');
formatSurface(ref.domain);
zs=[Zb(:);Zl(:)]; zspan=max(1e-2,max(zs)-min(zs));
for ax=findall(fig,'Type','axes').'
    zlim(ax,[min(zs)-0.04*zspan,max(zs)+0.04*zspan]);
    caxis(ax,[min(zs),max(zs)+1e-6]);
end
sgtitle(sprintf('固定初始参考面（拟合表示误差RMS %.4f cm，不是重构真值误差）', ...
    ref.bsplineToLagrangeRms_cm));
exportFigure(fig,fullfile(cfg.baseDir,'2022_reference_data_0.png'),cfg);
end

function plotComparison(out,ref,bsNow,cfg,savePath) %#ok<INUSD>
fig=figure('Name',['初始面 / 2022重构 / 2015对照：' out.filename], ...
    'Color','w','Position',[60 70 1550 650]);
[U,V]=deal(out.materialU_cm,out.materialV_cm);
subplot(1,3,1);
surf(out.reference.X_cm,out.reference.Y_cm,out.reference.Z_cm,'EdgeColor','none');
title('初始参考面（data_0）');formatSurface(ref.domain);
subplot(1,3,2);
surf(out.current.X_cm,out.current.Y_cm,out.current.Z_cm,'EdgeColor','none');
title(['2022 Lagrange + 不可伸长：' out.filename]);formatSurface(ref.domain);
subplot(1,3,3);
surf(U,V,out.current.Bspline2015Z_cm,'EdgeColor','none');
title('2015高度B样条（当前法向）');formatSurface(ref.domain);
% 固定三个坐标轴与色标范围：不能因为自动缩放让方法差异失真。
xs=[out.reference.X_cm(:);out.current.X_cm(:);U(:)];
ys=[out.reference.Y_cm(:);out.current.Y_cm(:);V(:)];
zs=[out.reference.Z_cm(:);out.current.Z_cm(:);out.current.Bspline2015Z_cm(:)];
zspan=max(1e-2,max(zs)-min(zs));
for ax=findall(fig,'Type','axes').'
    xlim(ax,[min(xs),max(xs)]);ylim(ax,[min(ys),max(ys)]);
    zlim(ax,[min(zs)-0.04*zspan,max(zs)+0.04*zspan]);
    caxis(ax,[min(zs),max(zs)+1e-6]);
end
sgtitle(sprintf('%s（8 IMU）| 2022法向拟合RMSE %.3f° | 长度误差RMS %.4f%%', ...
    out.filename,out.metrics.normalRMSE_deg,out.metrics.edgeRelativeRMS_pct));
exportFigure(fig,savePath,cfg);

% 材料中线X-Z截面对比。注意2022横坐标是重构后的空间X。
vMid=mean(ref.domain(2,:));u=linspace(ref.domain(1,1),ref.domain(1,2),200).';
R0=evalLagrange(ref.Q0,u,repmat(vMid,size(u)),ref);
R =evalLagrange(out.Q,u,repmat(vMid,size(u)),ref);
Zb=evalBspline(bsNow,u,repmat(vMid,size(u)),cfg);
fig2=figure('Name',['中心截面对比：' out.filename],'Color','w', ...
    'Position',[90 140 1080 480]);
plot(R0(:,1),R0(:,3),'k-','LineWidth',1.8);hold on;
plot(R(:,1),R(:,3),'r-','LineWidth',1.8);
plot(u,Zb,'b--','LineWidth',1.7);hold off;
grid on;axis equal;xlabel('空间X / cm');ylabel('空间Z / cm');
legend('初始data_0','2022（XY允许改变）','2015（XY保持不变）','Location','best');
title(sprintf('%s：材料V=%.1f cm中线（三条曲线均非真实形状基准）',out.filename,vMid));
exportFigure(fig2,fullfile(cfg.baseDir,['2022_' out.filename '_section.png']),cfg);
end

function formatSurface(domain)
shading interp;colormap(turbo);colorbar;
xlabel('空间X / cm');ylabel('空间Y / cm');zlabel('空间Z / cm');
view(42,28);daspect([1 1 1]);grid on;
axis vis3d;axis tight;
% 曲面实际范围可随不可伸长弯曲收缩，不人工拉伸XYZ维度。
end

function exportFigure(fig,path,cfg)
if exist('exportgraphics','file')==2
    exportgraphics(fig,path,'Resolution',cfg.jpegResolution,'BackgroundColor','white');
else
    print(fig,path,'-dpng',sprintf('-r%d',cfg.jpegResolution));
end
end
