function out = imu2022_diagnostics(Q,ref,data1,modelNtarget,LM,cfg,sourceCsv)
% IMU2022_DIAGNOSTICS 对计算结果做物理量检查、同材料点比较及整理输出。
% 没有激光/三维扫描真值时，禁止把拟合残差称为三维重构真值RMSE。
[UU,VV]=ndgrid(linspace(cfg.domain_cm(1,1),cfg.domain_cm(1,2),cfg.outNu),...
               linspace(cfg.domain_cm(2,1),cfg.domain_cm(2,2),cfg.outNv));
[B,~,~]=imu2022_lagrange_matrix(UU(:),VV(:),ref);
P0=B*ref.Q0_cm;P=B*Q;
% 2015同一批原始IMU测得的绝对世界法向：保持原程序absoluteQuaternion模式。
newMap=zeros(4,2,3);
for i=1:4
    newMap(i,1,:)=data1.normalWorld(i,:);
    newMap(i,2,:)=data1.normalWorld(i+4,:);
end
op=cfg.paper2015;
op.xOrigin=cfg.imuUV_cm(1,1);op.yOrigin=cfg.imuUV_cm(1,2);
op.z0=cfg.paper2015.anchorZ_cm;
BSnow=reconstruct_bspline_paper_from_normals(4,2,newMap,...
    cfg.pixelStep_cm(1),cfg.pixelStep_cm(2),op);
Z2015=bspline2015_evaluate(BSnow.model,UU,VV);
Z2015Ref=bspline2015_evaluate(ref.bspline2015.model,UU,VV);

[~,Bu,Bv]=imu2022_lagrange_matrix(cfg.imuUV_cm(:,1),cfg.imuUV_cm(:,2),ref);
sU=Bu*Q;sV=Bv*Q;
fittedNormal=cross(sU,sV,2);
mag=sqrt(sum(fittedNormal.^2,2));
if any(mag<1e-10),error('最终Lagrange曲面在IMU处有退化的法向。');end
fittedNormal=fittedNormal./mag;
angleErr=acosd(max(-1,min(1,sum(fittedNormal.*modelNtarget,2))));
[~,~,terms]=imu2022_residual_jacobian(Q(:),ref,modelNtarget,cfg);
relEdges=[terms.lengthUErrorFraction;terms.lengthVErrorFraction];
xyzDiff=P-P0;
absDiff=sqrt(sum(xyzDiff.^2,2));

out=struct();
out.sourceCSV=sourceCsv;
out.initialCSV=ref.referenceCSV;
out.method2015='Yamaura 2015 uniform bi-quadratic B-spline (separate solver)';
out.method2022=['Talon-Pellegrino 2022 Lagrange/metric constraints, ',...
               'with IMU normal measurement equation adaptation'];
out.materialU_cm=UU;
out.materialV_cm=VV;
out.reference.X_cm=reshape(P0(:,1),size(UU));
out.reference.Y_cm=reshape(P0(:,2),size(UU));
out.reference.Z_cm=reshape(P0(:,3),size(UU));
out.reference.BsplineZ_cm=Z2015Ref;
out.current2022.X_cm=reshape(P(:,1),size(UU));
out.current2022.Y_cm=reshape(P(:,2),size(UU));
out.current2022.Z_cm=reshape(P(:,3),size(UU));
out.current2015.X_cm=UU;
out.current2015.Y_cm=VV;
out.current2015.Z_cm=Z2015;
out.current2015.BsplineModel=BSnow.model;
out.current2015.normalFitRMSE_deg=BSnow.normalRMSE_deg;
out.controlQ0_cm=ref.Q0_cm;
out.controlQ_cm=Q;
out.imu.targetRawNormal=data1.normalWorld;
out.imu.targetCalibratedNormal=modelNtarget;
out.imu.fittedNormal2022=fittedNormal;
out.imu.normalAngularError_deg=angleErr;
out.imu.meanQuaternionWXYZ=data1.quaternionWXYZ;
out.imu.sampleStats=data1.stats;
out.metrics.normalFitRMSE_deg=sqrt(mean(angleErr.^2));
out.metrics.normalFitMax_deg=max(angleErr);
out.metrics.materialLengthRMSE_pct=100*sqrt(mean(relEdges.^2));
out.metrics.materialLengthMax_pct=100*max(abs(relEdges));
out.metrics.metricShearNormalizedRMS=sqrt(mean(terms.shearErrorFraction.^2));
out.metrics.maxPointDisplacement_cm=max(absDiff);
out.metrics.pointDisplacementRMS_cm=sqrt(mean(absDiff.^2));
out.metrics.referenceModelMisfitRMSE_deg=ref.referenceNormalRMSE_deg;
out.metrics.sourceCSV=data1.csv;
out.metrics.solver=LM;
out.metrics.warning=['这是测量拟合、离散不可伸长残差与对初始参考模型的位移，',...
    '不是独立真实三维形状的RMSE。数据0的参考面自身存在B样条近似误差。'];
out.modelAssumptions={ref.referenceAssumption,...
    'IMU局部z轴假定垂直于薄膜；每个传感器在data_0和新采样中的安装位置固定。',...
    '论文测角方程已替换成两条IMU法向正交方程；不能称作完全相同的传感器模型。',...
    '相对位移基于规范点定义；当薄膜发生整体运动时，绝对XYZ须外部定位。'};
end
