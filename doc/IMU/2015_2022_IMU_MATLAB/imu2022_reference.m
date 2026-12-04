function ref = imu2022_reference(data0,cfg)
% IMU2022_REFERENCE  首次使用data_0.csv建固定初始参考曲面。
% 重要物理限制：data_0初始曲面本身已弯曲，并不等于水平平面！
% 初始参考r0使用2015双二次B样条算出的z0(u,v)，设X0=u,Y0=v。
% 由于当前没有独立初始三维扫描，X0=u,Y0=v是工程假设，
% 对强弯曲且不可伸长的材料并非自动精确：会改变参考度量。
N=numel(cfg.sensorIDs);
assert(N==8 && isequal(cfg.sensorGrid,[4 2]),'当前版本按4x2的8只IMU组织');
normalMap=zeros(4,2,3);
for i=1:4
    normalMap(i,1,:)=data0.normalWorld(i,:);
    normalMap(i,2,:)=data0.normalWorld(i+4,:);
end
op=cfg.paper2015;
op.xOrigin=cfg.imuUV_cm(1,1);
op.yOrigin=cfg.imuUV_cm(1,2);
op.z0=cfg.paper2015.anchorZ_cm;
bs=reconstruct_bspline_paper_from_normals(4,2,normalMap,...
    cfg.pixelStep_cm(1),cfg.pixelStep_cm(2),op);
ref=struct();ref.version=cfg.version;
ref.referenceCSV=data0.csv;
ref.panelSize_cm=cfg.panelSize_cm;
ref.domain_cm=cfg.domain_cm;
ref.imuUV_cm=cfg.imuUV_cm;
ref.sensorIDs=cfg.sensorIDs;
ref.nodesU=linspace(cfg.domain_cm(1,1),cfg.domain_cm(1,2),cfg.NlagU);
ref.nodesV=linspace(cfg.domain_cm(2,1),cfg.domain_cm(2,2),cfg.NlagV);
[U,V]=ndgrid(ref.nodesU,ref.nodesV);
Z=bspline2015_evaluate(bs.model,U,V);
ref.Q0_cm=[U(:),V(:),Z(:)];
ref.bspline2015=bs;
ref.imu0=data0;
ref.model=imu2022_constraint_model(ref,cfg);
[~,Bu,Bv]=imu2022_lagrange_matrix(cfg.imuUV_cm(:,1),cfg.imuUV_cm(:,2),ref);
tU=Bu*ref.Q0_cm;tV=Bv*ref.Q0_cm;
ref.normalModel0=localNormals(tU,tV);
raw=data0.normalWorld;
ref.referenceNormalMismatch_deg=acosd(max(-1,min(1,sum(raw.*ref.normalModel0,2))));
ref.referenceNormalRMSE_deg=sqrt(mean(ref.referenceNormalMismatch_deg.^2));
[ug,vg]=ndgrid(linspace(cfg.domain_cm(1,1),cfg.domain_cm(1,2),cfg.outNu),...
                linspace(cfg.domain_cm(2,1),cfg.domain_cm(2,2),cfg.outNv));
Zb=bspline2015_evaluate(bs.model,ug,vg);
B=imu2022_lagrange_matrix(ug(:),vg(:),ref);
R=B*ref.Q0_cm;
ref.bsToLagrangeHeightRMSE_cm=sqrt(mean((R(:,3)-Zb(:)).^2));
ref.bsToLagrangeHeightMax_cm=max(abs(R(:,3)-Zb(:)));
ref.referenceAssumption=['参考面的Z来自data_0的2015 B样条估计，X0=u,Y0=v; ',...
    '没有独立测量初始材料的准确三维参数化；这是参考度量的系统性来源。'];
if max(ref.referenceNormalMismatch_deg)>3
    warning('data_0原始IMU法向与Lagrange参考面的最大不一致 %.2f 度。',...
        max(ref.referenceNormalMismatch_deg));
end
end

function n=localNormals(tu,tv)
n=cross(tu,tv,2);
d=sqrt(sum(n.^2,2));
if any(d<1e-10),error('参考面出现退化点，法向无法定义');end
n=n./d;
end
