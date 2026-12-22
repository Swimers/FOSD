function [r,J,terms] = imu2022_residual_jacobian(q,ref,targetNormal,cfg)
% IMU2022_RESIDUAL_JACOBIAN
% 对3*Nu*Nv个Lagrange控制点坐标分别给出完整非线性残差和解析雅可比。
% 排序：q=[X所有节点;Y所有节点;Z所有节点]，MATLAB列优先。
%
% 残差分组（均已无量纲化）:
%  (A) IMU法向：n_meas·r_u/|r_u|=0, n_meas·r_v/|r_v|=0。
%      这是用户8路IMU模型；2022原论文Eq.(24)(25)是相对光源的测角，
%      并非此方程，不能将两者标成原论文同一公式。
%  (B) 2022 Eq.(13)(14)：材料U/V边长的相对变化为0。
%  (C) 2022 Eq.(15)：r_u·r_v-r0_u·r0_v为0，按参考切向范数归一化。
%  (D) 规范自由度：固定一个参考点的XYZ，以及两点连线的Y变化。
%      这组仅在没有外部位置基准时定义坐标系，不是薄膜的真实固定约束。
%  (E) 可选真实测量锚点与公开的弱形状先验。
%
% 雅可比使用精确解析导数，不用暗中省略不可伸长项导数。
m=ref.model;nc=m.nc;Q=reshape(q,nc,3);
ns=size(m.Bus,1);
assert(isequal(size(targetNormal),[ns 3]),'目标法向尺寸应为8x3');

% ---- A：IMU测得的法向与当前两条参数切向正交 ------------------------
tu=m.Bus*Q;tv=m.Bvs*Q;
nu=max(1e-12,sqrt(sum(tu.^2,2)));
nv=max(1e-12,sqrt(sum(tv.^2,2)));
unitU=tu./nu;unitV=tv./nv;
eU=sum(unitU.*targetNormal,2);
eV=sum(unitV.*targetNormal,2);
rNormalU=cfg.wNormal*eU;
rNormalV=cfg.wNormal*eV;

% ---- B：材料线长度积分 ------------------------------------------------
tuLine=m.BuLine*Q;tvLine=m.BvLine*Q;
nuLine=max(1e-12,sqrt(sum(tuLine.^2,2)));
nvLine=max(1e-12,sqrt(sum(tvLine.^2,2)));
lengthU=m.Wu*(m.quadWeightsU.*nuLine);
lengthV=m.Wv*(m.quadWeightsV.*nvLine);
eLengthU=(lengthU-m.lengthU0_cm)./m.lengthU0_cm;
eLengthV=(lengthV-m.lengthV0_cm)./m.lengthV0_cm;
rLengthU=cfg.wLength*eLengthU;
rLengthV=cfg.wLength*eLengthV;

% ---- C：两个材料坐标切向方向的内积 ------------------------------------
tuM=m.Bum*Q;tvM=m.Bvm*Q;
dotCurrent=sum(tuM.*tvM,2);
eShear=(dotCurrent-m.dot0)./m.dotReferenceScale;
rShear=cfg.wShear*eShear;

% ---- D：坐标规范：一个位移参考 + 一个面内旋转参考 -----------------------
gaugePt=m.Bgauge*Q;
eGauge=(gaugePt-m.gaugeXYZ0).'/cfg.positionScale_cm;
eGauge=eGauge(:);
eYaw=((m.Bother-m.Bgauge)*Q(:,2)-m.gaugeDeltaY0)/cfg.positionScale_cm;
rGauge=cfg.wPositionGauge*eGauge;
rYaw=cfg.wYawGauge*eYaw;

% ---- E：若有独立的真实固定点位置；可选形状先验 ------------------------
nAnchor=size(m.Bphysical,1);
if nAnchor>0
    measuredXYZ=m.Bphysical*Q;
    ePhys=(measuredXYZ-m.physicalXYZ)/cfg.positionScale_cm;
    rPhysical=cfg.wPhysicalAnchors*ePhys(:);
else
    ePhys=zeros(0,3);rPhysical=zeros(0,1);
end
if cfg.wShapePrior>0
    rPrior=cfg.wShapePrior*(q-ref.Q0_cm(:))/cfg.positionScale_cm;
else
    rPrior=zeros(0,1);
end

r=[rNormalU;rNormalV;rLengthU;rLengthV;rShear;rGauge;rYaw;rPhysical;rPrior];
terms=struct();
terms.normalDotU=eU;terms.normalDotV=eV;
terms.lengthU_cm=lengthU;terms.lengthV_cm=lengthV;
terms.lengthUErrorFraction=eLengthU;terms.lengthVErrorFraction=eLengthV;
terms.shearErrorFraction=eShear;
terms.gaugePositionError_cm=norm(gaugePt-m.gaugeXYZ0);
terms.gaugeYawError_cm=((m.Bother-m.Bgauge)*Q(:,2)-m.gaugeDeltaY0);
terms.physicalAnchorError_cm=ePhys*cfg.positionScale_cm;
terms.shapePriorResidual=rPrior;
terms.coreResidualNorm=norm([rNormalU;rNormalV;rLengthU;rLengthV;rShear]);
terms.weightedCost=0.5*(r.'*r);
if nargout<2,J=[];return;end

% ---- 根据已知残差分组精确设置雅可比行索引 ------------------------------
pos=0;
iN_u=pos+(1:ns);pos=pos+ns;
iN_v=pos+(1:ns);pos=pos+ns;
iL_u=pos+(1:numel(lengthU));pos=pos+numel(lengthU);
iL_v=pos+(1:numel(lengthV));pos=pos+numel(lengthV);
iSh =pos+(1:numel(eShear));pos=pos+numel(eShear);
iGa =pos+(1:3);pos=pos+3;
iYaw=pos+1;pos=pos+1;
iPhys=pos+(1:numel(rPhysical));pos=pos+numel(rPhysical);
iPrior=pos+(1:numel(rPrior));pos=pos+numel(rPrior);
assert(pos==numel(r),'残差行索引与数量不一致');
J=zeros(pos,3*nc);

% 单位切向残差的链式法则：
% d(n·t/|t|)/dt = n/|t|-(n·t)t/|t|^3
% 长度积分的导数：d∫|t|ds/dQk=∫(t_k/|t|)*dBasis/ds ds。
for d=1:3
    col=(d-1)*nc+(1:nc);
    gradU=(targetNormal(:,d)-eU.*unitU(:,d))./nu;
    gradV=(targetNormal(:,d)-eV.*unitV(:,d))./nv;
    J(iN_u,col)=cfg.wNormal*bsxfun(@times,m.Bus,gradU);
    J(iN_v,col)=cfg.wNormal*bsxfun(@times,m.Bvs,gradV);

    quadDerivU=bsxfun(@times,m.BuLine,m.quadWeightsU.*tuLine(:,d)./nuLine);
    quadDerivV=bsxfun(@times,m.BvLine,m.quadWeightsV.*tvLine(:,d)./nvLine);
    intDerivU=m.Wu*quadDerivU;
    intDerivV=m.Wv*quadDerivV;
    J(iL_u,col)=cfg.wLength*bsxfun(@rdivide,intDerivU,m.lengthU0_cm);
    J(iL_v,col)=cfg.wLength*bsxfun(@rdivide,intDerivV,m.lengthV0_cm);

    % d(r_u·r_v)/dQk = (dBasis_u)*r_v[k]+(dBasis_v)*r_u[k].
    ddot=bsxfun(@times,m.Bum,tvM(:,d))+bsxfun(@times,m.Bvm,tuM(:,d));
    J(iSh,col)=cfg.wShear*bsxfun(@rdivide,ddot,m.dotReferenceScale);

    J(iGa(d),col)=cfg.wPositionGauge*m.Bgauge/cfg.positionScale_cm;
    if nAnchor>0
        targetRows=iPhys((d-1)*nAnchor+(1:nAnchor));
        J(targetRows,col)=cfg.wPhysicalAnchors*m.Bphysical/cfg.positionScale_cm;
    end
    if ~isempty(iPrior)
        targetRows=iPrior((d-1)*nc+(1:nc));
        J(targetRows,col)=(cfg.wShapePrior/cfg.positionScale_cm)*eye(nc);
    end
end
% 面内旋转规范，只约束第二点相对于第一点的Y变化。
J(iYaw,nc+(1:nc))=cfg.wYawGauge*(m.Bother-m.Bgauge)/cfg.positionScale_cm;
end
