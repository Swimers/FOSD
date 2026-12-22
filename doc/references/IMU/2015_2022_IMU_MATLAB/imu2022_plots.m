function imu2022_plots(ref,out,cfg,figureStem)
% IMU2022_PLOTS
% 所有图均自动标记【初始参考CSV】和【本次变形CSV】。
% 仅修改显示文字、图窗名与导出的图片内容，不修改任何数值重构结果。
% 初始参考来自ref.referenceCSV，当前变形文件来自out.sourceCSV。
%
% 图1：初始参考面；图2：2015/2022三维对比；
% 图3：中心截面；图4：诊断。全部使用中文明确标记data编号。
if nargin < 4, figureStem=''; end
[~,refName,refExt]=fileparts(char(ref.referenceCSV));
refFile=[refName,refExt];

if nargin<2 || isempty(out)
    [U,V]=ndgrid(linspace(cfg.domain_cm(1,1),cfg.domain_cm(1,2),cfg.outNu),...
                 linspace(cfg.domain_cm(2,1),cfg.domain_cm(2,2),cfg.outNv));
    [B,~,~]=imu2022_lagrange_matrix(U(:),V(:),ref);
    P=B*ref.Q0_cm;
    Z2015=bspline2015_evaluate(ref.bspline2015.model,U,V);
    f=figure('Name',sprintf('初始参考数据：%s',refFile),'NumberTitle','off',...
        'Color','w','Position',[50 50 1400 650]);
    subplot(1,2,1);
    surf(U,V,Z2015,'EdgeColor','none');
    formatAxes();
    title({sprintf('初始数据：%s',refFile),'2015 均匀双二次B样条初始面'},...
        'Interpreter','none','FontSize',12);
    subplot(1,2,2);
    surf(reshape(P(:,1),size(U)),reshape(P(:,2),size(U)),...
         reshape(P(:,3),size(U)),'EdgeColor','none');
    formatAxes();
    title({sprintf('初始数据：%s',refFile),'2022 Lagrange初始参考面'},...
        'Interpreter','none','FontSize',12);
    z=[Z2015(:);P(:,3)];
    commonColors(f,[min(z),max(z)]);
    sgtitle({sprintf('固定初始参考数据：%s（尚未加载变形CSV）',refFile),...
        sprintf('参考面表示转换高度RMS %.4f cm；不是真实形状误差',...
        ref.bsToLagrangeHeightRMSE_cm)},...
        'Interpreter','none','FontSize',13,'FontWeight','bold');
    if cfg.exportFigures
        savePng(f,fullfile(cfg.root,['reference_2022_',refName,'_full.png']));
    end
    return;
end

[~,curName,curExt]=fileparts(char(out.sourceCSV));
curFile=[curName,curExt];
dataPair=sprintf('参考：%s  →  当前变形：%s',refFile,curFile);

% 三幅三维曲面共用坐标范围、物理比例与高度色标。
xs=[out.reference.X_cm(:);out.current2022.X_cm(:);out.current2015.X_cm(:)];
ys=[out.reference.Y_cm(:);out.current2022.Y_cm(:);out.current2015.Y_cm(:)];
zs=[out.reference.Z_cm(:);out.current2022.Z_cm(:);out.current2015.Z_cm(:)];
f=figure('Name',sprintf('%s | 2015/2022三维重构',dataPair),...
    'NumberTitle','off','Color','w','Position',[35 60 1700 730]);

subplot(1,3,1);
surf(out.reference.X_cm,out.reference.Y_cm,out.reference.Z_cm,'EdgeColor','none');
formatAxes();
title({sprintf('初始参考面：%s',refFile),'基于data_0建立，后续保持不变'},...
    'Interpreter','none','FontSize',12);

subplot(1,3,2);
surf(out.current2022.X_cm,out.current2022.Y_cm,out.current2022.Z_cm,...
    'EdgeColor','none');
formatAxes();
title({sprintf('变形数据：%s',curFile),'2022 Lagrange + 不可伸长 + IMU'},...
    'Interpreter','none','FontSize',12);

subplot(1,3,3);
surf(out.current2015.X_cm,out.current2015.Y_cm,out.current2015.Z_cm,...
    'EdgeColor','none');
formatAxes();
title({sprintf('变形数据：%s',curFile),'2015 均匀双二次B样条（绝对法向）'},...
    'Interpreter','none','FontSize',12);

commonColors(f,[min(zs),max(zs)]);
pad=0.03*max(max(zs)-min(zs),1);
axesList=findall(f,'Type','axes');
for k=1:numel(axesList)
    ax=axesList(k);
    xlim(ax,[min(xs),max(xs)]);
    ylim(ax,[min(ys),max(ys)]);
    zlim(ax,[min(zs)-pad,max(zs)+pad]);
end
sgtitle({dataPair,...
    sprintf('2022法向RMSE=%.3f°；材料边长RMS变化=%.4f%%；未知量=%d；核心秩=%d',...
    out.metrics.normalFitRMSE_deg,out.metrics.materialLengthRMSE_pct,...
    out.metrics.solver.numUnknowns,out.metrics.solver.coreJacobianRank)},...
    'Interpreter','none','FontSize',13,'FontWeight','bold');
if cfg.exportFigures,savePng(f,[figureStem,'_surfaces.png']);end

% 中心截面：2022使用当前空间X；2015以材料坐标作为XY。
uc=linspace(cfg.domain_cm(1,1),cfg.domain_cm(1,2),240).';
vc=mean(cfg.domain_cm(2,:))*ones(size(uc));
Bc=imu2022_lagrange_matrix(uc,vc,ref);
P0=Bc*out.controlQ0_cm;
P=Bc*out.controlQ_cm;
Z2015=bspline2015_evaluate(out.current2015.BsplineModel,uc,vc);
f2=figure('Name',sprintf('%s | 中心截面',dataPair),...
    'NumberTitle','off','Color','w','Position',[100 110 1180 630]);
plot(P0(:,1),P0(:,3),'k-','LineWidth',1.8);hold on;
plot(P(:,1),P(:,3),'r-','LineWidth',1.8);
plot(uc,Z2015,'b--','LineWidth',1.8);hold off;
legend({sprintf('初始：%s（Lagrange参考）',refFile),...
        sprintf('变形：%s（2022方法）',curFile),...
        sprintf('变形：%s（2015方法）',curFile)},...
        'Location','best','Interpreter','none');
grid on;axis equal;
xlabel('空间X（cm）');ylabel('空间Z（cm）');
title({dataPair,'材料V方向中线X-Z；三个截面不是独立形状真值'},...
    'Interpreter','none','FontSize',13);
if cfg.exportFigures,savePng(f2,[figureStem,'_section.png']);end

% 诊断：图窗标题和总标题明确写出实际变形CSV文件名。
f3=figure('Name',sprintf('%s | IMU拟合和求解诊断',dataPair),...
    'NumberTitle','off','Color','w','Position',[120 85 1500 570]);
subplot(1,3,1);
bar(out.imu.normalAngularError_deg);grid on;
xticklabels(arrayfun(@num2str,cfg.sensorIDs,'UniformOutput',false));
xlabel('IMU编号');ylabel('法向夹角（°）');
title('当前变形数据：8个IMU法向拟合误差');
subplot(1,3,2);
terms=out.metrics.solver.terms;
bar(100*[terms.lengthUErrorFraction;terms.lengthVErrorFraction]);grid on;
xlabel('不可伸长网格边');ylabel('长度变化（%）');
title('材料线积分长度守恒残差');
subplot(1,3,3);
hist=out.metrics.solver.history;
semilogy(hist(:,1),max(hist(:,2),realmin),'LineWidth',1.5);grid on;
xlabel('LM迭代次数');ylabel('0.5||f||²');
title('当前变形数据：非线性目标函数');
sgtitle({dataPair,'约束残差是内部一致性，不是真实三维形状精度'},...
    'Interpreter','none','FontSize',13,'FontWeight','bold');
if cfg.exportFigures,savePng(f3,[figureStem,'_diagnostics.png']);end
end

function formatAxes()
shading interp;colormap(turbo);colorbar;
xlabel('空间X（cm）');ylabel('空间Y（cm）');zlabel('空间Z（cm）');
view(42,28);grid on;axis vis3d;daspect([1 1 1]);
end

function commonColors(fig,limit)
if limit(2)-limit(1)<1e-8,limit=limit+[-0.01 0.01];end
ax=findall(fig,'Type','axes');
for k=1:numel(ax),caxis(ax(k),limit);end
end

function savePng(fig,path)
if exist('exportgraphics','file')==2
    exportgraphics(fig,path,'Resolution',220,'BackgroundColor','white');
else
    print(fig,path,'-dpng','-r220');
end
end
