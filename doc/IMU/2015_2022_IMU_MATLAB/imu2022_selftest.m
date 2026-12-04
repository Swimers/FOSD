function report = imu2022_selftest(ref,cfg)
% IMU2022_SELFTEST：不需要模拟真值即可做的可重复代数检查。
% 1) 参考曲面零形变残差；2) 解析J对比中心差分；
% 3) 对真实3D刚体旋转，核心法向/材料长度/角度残差应回到0；
% 4) B样条能重构已知平面的常数坡度。
Q0=ref.Q0_cm;n0=ref.normalModel0;
[r,J,t]=imu2022_residual_jacobian(Q0(:),ref,n0,cfg);
refErr=norm(r,inf);
if ~isempty(cfg.physicalAnchorsUV_cm)
    % 真实目标锚点可能不在初始位置，零形变全残差不应要求为0。
    refErr=norm(r(1:ref.model.nPhysicalEquations),inf);
end
assert(refErr<1e-8,'data_0无相对变形时残差不为0，最大值=%.2g',refErr);

% B矩阵 partition-of-unity + 一阶导数的列和必须满足1与0。
qs=linspace(cfg.domain_cm(1,1),cfg.domain_cm(1,2),13).';
vs=linspace(cfg.domain_cm(2,1),cfg.domain_cm(2,2),13).';
[B,Bu,Bv]=imu2022_lagrange_matrix(qs,vs,ref);
assert(max(abs(sum(B,2)-1))<1e-10,'Lagrange分割统一性失败');
assert(max(abs(sum(Bu,2)))<1e-10 && max(abs(sum(Bv,2)))<1e-10,...
    'Lagrange常数场的导数不为零');

% 解析Jacobian逐列数值差分，包含长度积分及剪切部分。
idx=unique(round(linspace(1,numel(Q0),min(12,numel(Q0)))));
epsPerturb=1e-5;
maxJErr=0;
for k=idx
    p=Q0(:);a=p;b=p;a(k)=a(k)+epsPerturb;b(k)=b(k)-epsPerturb;
    rp=imu2022_residual_jacobian(a,ref,n0,cfg);
    rm=imu2022_residual_jacobian(b,ref,n0,cfg);
    fd=(rp-rm)/(2*epsPerturb);
    err=max(abs(fd-J(:,k)));maxJErr=max(maxJErr,err);
end
assert(maxJErr<2e-5,'解析雅可比检查未通过，最大差值 %.3g',maxJErr);

% 刚体转动前后，参考长度与切向内积保持一致，法向也随之旋转。
theta=6*pi/180;
R=[cos(theta),0,sin(theta);0,1,0;-sin(theta),0,cos(theta)];
Qr=(R*Q0.').';nr=(R*n0.').';
[~,~,termsRigid]=imu2022_residual_jacobian(Qr(:),ref,nr,cfg);
assert(termsRigid.coreResidualNorm<1e-8,...
    '刚体旋转测试未通过：核心约束应保持不变');

% 用已知平面坡度测试2015梯度恢复能力。
p=0.075;q=-0.045;nn=[-p -q 1];nn=nn/norm(nn);
nmap=repmat(reshape(nn,1,1,3),[4 2 1]);
opts=cfg.paper2015;opts.xOrigin=cfg.imuUV_cm(1,1);opts.yOrigin=cfg.imuUV_cm(1,2);
opts.lambda=0;opts.z0=0;
bs=reconstruct_bspline_paper_from_normals(4,2,nmap,20,20,opts);
[~,px,py]=bspline2015_evaluate(bs.model,qs,vs);
planeErr=max([max(abs(px-p)),max(abs(py-q))]);
assert(planeErr<1e-7,'2015平面坡度恢复测试未通过：%.3g',planeErr);

% 2022原论文光源角度Eq.(24)(25)单独实现，也要做Jacobian差分检查。
% 注意该光学模块不参与用户IMU数据主重构，只测试数学公式自身。
opticalOrigin=[45 31 -80];
zeroMeasure=zeros(size(ref.imuUV_cm,1),2);
[~,~,tanPred]=imu2022_original_angle_constraints(Q0,ref,...
    ref.imuUV_cm,zeroMeasure,opticalOrigin);
[rOpt,JOpt]=imu2022_original_angle_constraints(Q0,ref,...
    ref.imuUV_cm,tanPred,opticalOrigin);
assert(norm(rOpt,inf)<1e-10,'2022原始光学角度方程自检失败');
maxOpticalJacErr=0;
for k=idx
    a=Q0(:);b=a;a(k)=a(k)+epsPerturb;b(k)=b(k)-epsPerturb;
    rp=imu2022_original_angle_constraints(reshape(a,[],3),ref,...
        ref.imuUV_cm,tanPred,opticalOrigin);
    rm=imu2022_original_angle_constraints(reshape(b,[],3),ref,...
        ref.imuUV_cm,tanPred,opticalOrigin);
    fd=(rp-rm)/(2*epsPerturb);
    maxOpticalJacErr=max(maxOpticalJacErr,max(abs(fd-JOpt(:,k))));
end
assert(maxOpticalJacErr<2e-5,'2022光学角方程解析J检查失败: %.3g',maxOpticalJacErr);

report=struct('referenceZeroResidualMax',refErr,'jacobianFiniteDiffMax',maxJErr,...
   'rigidRotationCoreNorm',termsRigid.coreResidualNorm,'bsplinePlaneSlopeMax',planeErr,...
   'originalPaperAngleJacobianMax',maxOpticalJacErr,...
   'status','基础数学自检通过，不代表真实IMU形状精度验证');
fprintf(['数学自检：零形变 %.2e，IMU解析J %.2e，刚体 %.2e，',...
    '2015平面 %.2e，2022光学解析J %.2e\n'],...
    refErr,maxJErr,termsRigid.coreResidualNorm,planeErr,maxOpticalJacErr);
end
