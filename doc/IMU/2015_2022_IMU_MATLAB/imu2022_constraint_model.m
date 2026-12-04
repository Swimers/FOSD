function model = imu2022_constraint_model(ref,cfg)
% IMU2022_CONSTRAINT_MODEL
% 复现Talon & Pellegrino (2022) Sec.3 Eq.(13)-(15) 的离散约束形式：
%   沿u网格边积分 |r_u| du 保持不变
%   沿v网格边积分 |r_v| dv 保持不变
%   在交点r_u·r_v保持不变
% 参考侧所有长度与内积在data_0建模时一次计算，以后不允许重建。
Q0=ref.Q0_cm;nc=size(Q0,1);
model=struct();model.nc=nc;
model.numUnknowns=3*nc;
model.sensorUV=ref.imuUV_cm;
[model.Bs,model.Bus,model.Bvs]=...
    imu2022_lagrange_matrix(ref.imuUV_cm(:,1),ref.imuUV_cm(:,2),ref);

mu=linspace(ref.domain_cm(1,1),ref.domain_cm(1,2),cfg.NmetricU);
mv=linspace(ref.domain_cm(2,1),ref.domain_cm(2,2),cfg.NmetricV);
model.metricNodesU=mu;model.metricNodesV=mv;
[UM,VM]=ndgrid(mu,mv);
model.metricUV=[UM(:) VM(:)];
[~,model.Bum,model.Bvm]=imu2022_lagrange_matrix(UM(:),VM(:),ref);
t0u=model.Bum*Q0;t0v=model.Bvm*Q0;
model.dot0=sum(t0u.*t0v,2);
model.dotReferenceScale=max(1e-9,sqrt(sum(t0u.^2,2)).*sqrt(sum(t0v.^2,2)));

if cfg.gaussOrder==4
    xi=[-0.8611363115940526;-0.3399810435848563;...
          0.3399810435848563; 0.8611363115940526];
    wi=[0.3478548451374538;0.6521451548625461;...
        0.6521451548625461;0.3478548451374538];
else
    error('请先在此函数中给出其他阶Gauss-Legendre求积节点和权重。');
end

% 每一条u方向边积分∫|r_u|du，v坐标固定在某一条网格横线。
[uLineU,vLineU,weightU,segU,numSegU]=edgeQuadrature(mu,mv,xi,wi,'u');
[~,model.BuLine,~]=imu2022_lagrange_matrix(uLineU,vLineU,ref);
model.Wu=sparse(segU,(1:numel(segU))',1,numSegU,numel(segU));
model.quadWeightsU=weightU;
u0=model.BuLine*Q0;
model.lengthU0_cm=model.Wu*(weightU.*sqrt(sum(u0.^2,2)));

% 每一条v方向边积分∫|r_v|dv，u坐标固定在某一条网格竖线。
[uLineV,vLineV,weightV,segV,numSegV]=edgeQuadrature(mu,mv,xi,wi,'v');
[~,~,model.BvLine]=imu2022_lagrange_matrix(uLineV,vLineV,ref);
model.Wv=sparse(segV,(1:numel(segV))',1,numSegV,numel(segV));
model.quadWeightsV=weightV;
v0=model.BvLine*Q0;
model.lengthV0_cm=model.Wv*(weightV.*sqrt(sum(v0.^2,2)));

% 只有消除全局平移及未观测面内旋转的规范约束，
% 不等于物理固定点边界条件（后者必须有独立3D实测）。
[model.Bgauge,~,~]=imu2022_lagrange_matrix(...
    ref.imuUV_cm(cfg.gaugeSensor,1),ref.imuUV_cm(cfg.gaugeSensor,2),ref);
[model.Bother,~,~]=imu2022_lagrange_matrix(...
    ref.imuUV_cm(cfg.gaugeOtherSensor,1),ref.imuUV_cm(cfg.gaugeOtherSensor,2),ref);
model.gaugeXYZ0=model.Bgauge*Q0;
model.gaugeDeltaY0=(model.Bother-model.Bgauge)*Q0(:,2);
model.gaugeDeltaX0=(model.Bother-model.Bgauge)*Q0(:,1);
% 若已有独立测得的真实固定位置信息，可另加实际锚点：
if isempty(cfg.physicalAnchorsUV_cm)
    model.Bphysical=zeros(0,nc);model.physicalXYZ=zeros(0,3);
else
    assert(size(cfg.physicalAnchorsUV_cm,2)==2,'物理锚点UV应为Nx2');
    assert(isequal(size(cfg.physicalAnchorsXYZ_cm),[size(cfg.physicalAnchorsUV_cm,1) 3]),...
        '物理锚点XYZ应为Nx3');
    model.Bphysical=imu2022_lagrange_matrix(...
        cfg.physicalAnchorsUV_cm(:,1),cfg.physicalAnchorsUV_cm(:,2),ref);
    model.physicalXYZ=cfg.physicalAnchorsXYZ_cm;
end
model.nSensorEquations=2*size(ref.imuUV_cm,1);
model.nLengthUEquations=numel(model.lengthU0_cm);
model.nLengthVEquations=numel(model.lengthV0_cm);
model.nShearEquations=numel(model.dot0);
model.nPhysicalEquations=model.nSensorEquations+model.nLengthUEquations+...
    model.nLengthVEquations+model.nShearEquations;
assert(all(model.lengthU0_cm>0) && all(model.lengthV0_cm>0),...
    '参考面存在零长积分边，不能构造不可伸长约束');
end

function [uq,vq,wq,seg,nSegment]=edgeQuadrature(U,V,x,w,which)
uq=[];vq=[];wq=[];seg=[];nSegment=0;
if strcmp(which,'u')
    for j=1:numel(V)
        for i=1:numel(U)-1
            nSegment=nSegment+1;
            half=(U(i+1)-U(i))/2;mid=(U(i+1)+U(i))/2;
            uq=[uq;mid+half*x]; %#ok<AGROW>
            vq=[vq;V(j)*ones(numel(x),1)]; %#ok<AGROW>
            wq=[wq;half*w]; %#ok<AGROW>
            seg=[seg;nSegment*ones(numel(x),1)]; %#ok<AGROW>
        end
    end
else
    for i=1:numel(U)
        for j=1:numel(V)-1
            nSegment=nSegment+1;
            half=(V(j+1)-V(j))/2;mid=(V(j+1)+V(j))/2;
            uq=[uq;U(i)*ones(numel(x),1)]; %#ok<AGROW>
            vq=[vq;mid+half*x]; %#ok<AGROW>
            wq=[wq;half*w]; %#ok<AGROW>
            seg=[seg;nSegment*ones(numel(x),1)]; %#ok<AGROW>
        end
    end
end
end
