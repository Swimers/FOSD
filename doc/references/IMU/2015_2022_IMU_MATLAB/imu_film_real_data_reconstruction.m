%% imu_film_reconstruction_fixed_camera_cm.m
% 90 cm x 61 cm 薄膜：8 个 IMU 实测 CSV -> 法向量 -> B 样条曲面。
% 绘图修正版：所有坐标均为 cm；三维曲面采用 X:Y:Z = 1:1:1 真实物理比例。
% 本版本不压缩/放大原始重构高度，也不改变 B 样条拟合结果。
%
% 布局（x 向右，y 向上，原点为薄膜左下角）：
%   54 -- 55 -- 56 -- 57     y = 41 cm
%   50 -- 51 -- 52 -- 53     y = 21 cm
%   x = 15, 35, 55, 75 cm
%
% 本脚本支持两种数据：
%   absoluteQuaternion：静态固定形状；直接由公共世界系的姿态取法向量。
%   relativeToReference：有无载平面基准时，用相对姿态消除安装偏角。
% 每个 IMU 的本地 z 轴应垂直于薄膜，x/y 轴分别沿薄膜 x/y。法向量
% 只能给出相对高度，因此本程序固定 50 号 IMU 的重构高度为 0 cm。

clear; clc; close all;

thisFile = mfilename('fullpath');
thisDir = fileparts(thisFile);

%% 1. 数据和姿态处理配置
cfg = struct();

% 当前 CSV。若文件不在本脚本同一文件夹，请改为完整路径。
cfg.targetCsv = fullfile(thisDir,'data_0.csv');
% 当前对话的临时文件名带有序号；此分支使所附数据可以直接运行，
% 不影响你日后使用原始名称 data_0.csv。
if ~isfile(cfg.targetCsv) && isfile(fullfile(thisDir,'04-data_0.csv'))
    cfg.targetCsv = fullfile(thisDir,'04-data_0.csv');
end

% 本次实验：四角固定后的凹面保持静止采集 1 min，故使用绝对姿态。
% 该模式会平均每个设备的整段有效记录，不能填写 referenceCsv。
% 若以后采集“无载平面 -> 变形”过程，则改为 "relativeToReference"，
% 并填入无载平整时的 referenceCsv。
cfg.normalMode = "absoluteQuaternion";

% relativeToReference 模式才使用以下参数。
cfg.referenceCsv = "";
cfg.nReferenceSamplesPerImu = 10;
cfg.nTargetSamplesPerImu = 20;

% CSV 的第 28..31 列为 [q0,q1,q2,q3]。绝大多数此类记录仪为 [w,x,y,z]；
% 若厂家文档定义为 [x,y,z,w]，改为 "xyzw"。
cfg.quaternionOrder = "wxyz";

% 姿态四元数的旋转约定。你的当前数据用 bodyToWorld：50 号在左侧
% 的法向 n_x 为正、53 号在右侧的 n_x 为负，符合凹面形状。
% 若已知凹面左右斜率与图相反，才改为 "worldToBody"。
cfg.quaternionConvention = "bodyToWorld";

% 若数据中某个 IMU 临时掉线，可把对应权重设为 0，例如
% cfg.weights = [1 1; 1 1; 1 0; 1 1]（行按 x，列按 y）。
cfg.weights = ones(4,2);

% 法向量可靠性阈值与论文式(20)的 fairing 系数。当前法向量稳定且只
% 有 4x2 个采样，使用 lambda=0 以保留测得曲率；若出现控制网波动，
% 可按论文含义从 0.1 起逐步增大（论文示例使用 0.25 或 10）。
cfg.nzMin = 0.10;
cfg.lambda = 0;
cfg.evalPerPixel = 20;

% 统一 data_0 与 data_3 的三维图视野（单位：cm、deg）
% 这一组高度范围覆盖当前两张截图；如果将来数据超出范围，请一并调大。
cfg.comparePlotZLim_cm = [-15 2];
cfg.compareCameraDistance_cm = 180;
cfg.compareCameraViewAngle_deg = 24;
cfg.compareAzimuth_deg = 42;
cfg.compareElevation_deg = 28;

% 当前选择：严格论文的均匀双二次 B 样条法向图重构。只显示法向图
% 对应的可重构区域；不显示控制点/控制网，也不外推薄膜四角。
% 可选 "fixedCornersParaboloid" 是此前用于全薄膜边界外推的工程模型，
% 它不是论文原方法。
cfg.surfaceModel = "paperBspline";
% 仅 fixedCornersParaboloid 模式使用以下四项：
cfg.cornerHeights_cm = [0; 0; 0; 0];  % cm
cfg.cornerWeight = 100;
cfg.heightConstraintScale_cm = 2;  % cm
cfg.evalNx = 181;
cfg.evalNy = 123;

%% 2. 薄膜和 IMU 实际坐标（单位统一为 cm）
panel.Lx = 90;       % cm
panel.Ly = 61;       % cm
sensorX = [15 35 55 75]';  % cm
sensorY = [21 41];         % cm
dx = 20;             % cm
dy = 20;             % cm

% normalMap(i,j,:) 的 i 沿 x（左到右）、j 沿 y（下到上）。
% 该映射同时兼容 CSV 中 "COM12_9600_51" 和 "COM1251" 两种名称，
% 因为程序只取设备名末尾两位作为编号。
imuIdMap = ["50" "51" "52" "53"; ...
            "54" "55" "56" "57"];

%% 3. 读取、按设备编号分组，并以四元数平均抑制静态噪声
targetData = readImuQuaternionCsv(cfg.targetCsv,cfg.quaternionOrder);
if cfg.normalMode == "relativeToReference"
    if strlength(cfg.referenceCsv) > 0
        referenceData = readImuQuaternionCsv(cfg.referenceCsv,cfg.quaternionOrder);
        useSeparateReference = true;
    else
        referenceData = targetData;
        useSeparateReference = false;
        warning(['未提供单独的无载基准 CSV：将当前 CSV 每个设备最早的 %d 条记录 ', ...
                 '当作基准。仅当这些记录确实是未加载状态时，此结果才有物理意义。'], ...
                 cfg.nReferenceSamplesPerImu);
    end
elseif cfg.normalMode ~= "absoluteQuaternion"
    error('cfg.normalMode 必须为 "absoluteQuaternion" 或 "relativeToReference"。');
end

M = numel(sensorX);
N = numel(sensorY);
normalMap = nan(M,N,3);
sampleSummary = table('Size',[M*N 5], ...
    'VariableTypes',{'string','double','double','double','double'}, ...
    'VariableNames',{'ImuId','ReferenceSamples','TargetSamples', ...
                     'ReferenceAngularStd_deg','TargetAngularStd_deg'});

row = 0;
for j = 1:N
    for i = 1:M
        row = row + 1;
        id = imuIdMap(j,i);
        qNowAll = quaternionRowsForId(targetData,id);

        if cfg.normalMode == "absoluteQuaternion"
            % 静态凹面：整段 1 min 数据共同估计该传感器的姿态。
            qNow = takeSamples(qNowAll,0,'all');
            qNowMean = meanQuaternion(qNow);
            n = absoluteNormal(qNowMean,cfg.quaternionConvention);
            qRef = zeros(0,4);
            qRefMean = [NaN NaN NaN NaN];
        else
            qRefAll = quaternionRowsForId(referenceData,id);
            if useSeparateReference
                qRef = takeSamples(qRefAll,cfg.nReferenceSamplesPerImu,'all');
            else
                qRef = takeSamples(qRefAll,cfg.nReferenceSamplesPerImu,'first');
            end
            qNow = takeSamples(qNowAll,cfg.nTargetSamplesPerImu,'last');
            qRefMean = meanQuaternion(qRef);
            qNowMean = meanQuaternion(qNow);
            n = relativeNormal(qRefMean,qNowMean,cfg.quaternionConvention);
        end

        % 法向朝向统一为薄膜 +z；超过 90 deg 的翻转不属于本模型适用范围。
        if n(3) < 0, n = -n; end
        normalMap(i,j,:) = reshape(n,1,1,3);

        sampleSummary.ImuId(row) = id;
        sampleSummary.ReferenceSamples(row) = size(qRef,1);
        sampleSummary.TargetSamples(row) = size(qNow,1);
        if isempty(qRef)
            sampleSummary.ReferenceAngularStd_deg(row) = NaN;
        else
            sampleSummary.ReferenceAngularStd_deg(row) = quaternionAngularStd(qRef,qRefMean);
        end
        sampleSummary.TargetAngularStd_deg(row) = quaternionAngularStd(qNow,qNowMean);
    end
end

%% 4. 从实测法向量重构高度场
opts = struct();
opts.lambda = cfg.lambda;
opts.anchorHeight = 0;
opts.anchorIJ = [1,1];       % 50 号 IMU 的高度定义为 0
opts.anchorWeight = 1e6;
opts.nzMin = cfg.nzMin;
opts.evalPerPixel = cfg.evalPerPixel;
opts.weights = cfg.weights;
opts.xOrigin = sensorX(1);  % 传感器并不位于薄膜边缘，不能写成 0
opts.yOrigin = sensorY(1);

if cfg.surfaceModel == "paperBspline"
    paperOpts = struct('lambda',cfg.lambda,'z0',0, ...
        'xOrigin',sensorX(1),'yOrigin',sensorY(1), ...
        'weights',cfg.weights,'nzMin',cfg.nzMin, ...
        'evalPerPixel',cfg.evalPerPixel);
    result = reconstruct_bspline_paper_from_normals(M,N,normalMap,dx,dy,paperOpts);
elseif cfg.surfaceModel == "fixedCornersParaboloid"
    result = fitFixedCornerParaboloid(sensorX,sensorY,normalMap,panel,cfg);
elseif cfg.surfaceModel == "sensorRegionBspline"
    % 仅用于对照：此模型只会输出 IMU 外框内的区域，不会覆盖整张薄膜。
    result = reconstruct_bspline_from_normals(M,N,normalMap,dx,dy,opts);
else
    error(['cfg.surfaceModel 必须为 "paperBspline"、"fixedCornersParaboloid" ', ...
           '或 "sensorRegionBspline"。']);
end

%% 5. 确定论文法向图对应的可重构显示区域
% 论文将每个法向量视为对应采样单元中心的法向量。
% 对当前 4x2 个法向量、dx=dy=20 cm，理论区域为 80 cm x 40 cm。
% 优先使用重构函数返回的 domainXY，保证显示坐标与实际曲面参数域一致。
expectedPaperDomain = [sensorX(1)-dx/2, sensorX(end)+dx/2; ...
                       sensorY(1)-dy/2, sensorY(end)+dy/2];

if isfield(result,'domainXY') && isequal(size(result.domainXY),[2 2]) ...
        && all(isfinite(result.domainXY(:)))
    displayDomain = result.domainXY;
elseif cfg.surfaceModel == "paperBspline"
    displayDomain = expectedPaperDomain;
else
    displayDomain = [min(result.X(:)), max(result.X(:)); ...
                     min(result.Y(:)), max(result.Y(:))];
end

if cfg.surfaceModel == "paperBspline"
    expectedSpan = [M*dx, N*dy];
    actualSpan = [diff(displayDomain(1,:)), diff(displayDomain(2,:))];
    if any(abs(actualSpan-expectedSpan) > 1e-8)
        warning(['曲面域尺寸与传感器单元覆盖范围不一致。', ...
                 '预期为 %.1f cm x %.1f cm，当前返回为 %.1f cm x %.1f cm。', ...
                 '绘图将按重构函数返回的 domainXY 显示。'], ...
                 expectedSpan(1), expectedSpan(2), ...
                 actualSpan(1), actualSpan(2));
    end
end

% 用 NaN 隐去显示域以外的曲面网格点，避免绘出可重构区域之外的曲面。
Zplot = result.Z;
plotTol = 1e-10;
outsideDisplayDomain = ...
    result.X < displayDomain(1,1)-plotTol | ...
    result.X > displayDomain(1,2)+plotTol | ...
    result.Y < displayDomain(2,1)-plotTol | ...
    result.Y > displayDomain(2,2)+plotTol;
Zplot(outsideDisplayDomain) = NaN;

%% 6. 结果表和图
[Xs,Ys] = ndgrid(sensorX,sensorY);
normalTable = table(reshape(imuIdMap.',[],1), Xs(:), Ys(:), ...
    reshape(normalMap(:,:,1),[],1), reshape(normalMap(:,:,2),[],1), ...
    reshape(normalMap(:,:,3),[],1), result.Zsensor(:), ...
    'VariableNames',{'ImuId','X_cm','Y_cm','nx','ny','nz','Z_relative_cm'});

disp('每个 IMU 的样本质量（角标准差越小越稳定）：');
disp(sampleSummary);
disp('用于重构的法向量及相对高度：');
disp(normalTable);

fig = figure('Color','w','Position',[100 100 1280 560]);
tl = tiledlayout(fig,1,2,'TileSpacing','compact','Padding','compact');

%% 左图：只显示论文 B 样条法向图覆盖的重构区域，不显示控制点和薄膜外框
ax3 = nexttile;
surf(result.X,result.Y,Zplot,'EdgeColor','none');
hold on;
plot3(Xs(:),Ys(:),result.Zsensor(:), ...
    'ko','MarkerFaceColor','w','MarkerSize',5);
hold off;
xlim(displayDomain(1,:));
ylim(displayDomain(2,:));

% 关键修正：三个坐标轴都以 cm 为单位，并保持真实的 1:1:1 物理比例。
% 原程序只有 axis vis3d，没有统一 DataAspectRatio，
% MATLAB 可能把 Z 方向自动放大，造成凹陷在视觉上显得过深。
% 注意：这里不改变 result.Z，也不对重构结果乘任何比例系数。
validSurfaceZ = Zplot(isfinite(Zplot));
validSensorZ = result.Zsensor(isfinite(result.Zsensor));
if isempty(validSurfaceZ)
    error('可重构区域内没有有效高度，无法绘图。');
end
visibleZ = [validSurfaceZ(:); validSensorZ(:)];
zMinimum_cm = min(visibleZ);
zMaximum_cm = max(visibleZ);
% 两次运行使用同一个固定高度范围，防止 MATLAB 自动改变相机缩放。
compareZLim = cfg.comparePlotZLim_cm;
assert(isnumeric(compareZLim) && numel(compareZLim)==2 && ...
    all(isfinite(compareZLim)) && compareZLim(1)<compareZLim(2), ...
    'cfg.comparePlotZLim_cm 必须是有效的 [下限 上限]。');
if zMinimum_cm < compareZLim(1) || zMaximum_cm > compareZLim(2)
    error(['本次高度 %.3f..%.3f cm 超出统一显示范围 %.3f..%.3f cm。' ...
           '请扩大 cfg.comparePlotZLim_cm，再对所有数据使用同一范围。'], ...
          zMinimum_cm,zMaximum_cm,compareZLim(1),compareZLim(2));
end
zlim(ax3,compareZLim);

daspect(ax3,[1 1 1]);          % X、Y、Z：每 1 cm 的图示长度相同
view(ax3,cfg.compareAzimuth_deg,cfg.compareElevation_deg);
axis(ax3,'vis3d');
camproj(ax3,'orthographic');
grid on;
xlabel('x / cm');
ylabel('y / cm');
zlabel('相对高度 z / cm');
if cfg.surfaceModel == "paperBspline"
    title(sprintf('B 样条重构（%.0f cm × %.0f cm，真实比例）', ...
        diff(displayDomain(1,:)),diff(displayDomain(2,:))));
else
    title('B 样条重构曲面（仅显示计算域）');
end
cb = colorbar;
caxis(ax3,compareZLim);  % 两组数据也共用同一颜色尺度
ylabel(cb,'相对高度 / cm');
colormap turbo;

%% 右图：只显示重构区域内的实测法向量，不显示薄膜虚线框
nexttile;
quiver(Xs(:),Ys(:),reshape(normalMap(:,:,1),[],1), ...
    reshape(normalMap(:,:,2),[],1),0.35,'LineWidth',1.4);
hold on;
plot(Xs(:),Ys(:),'ko','MarkerFaceColor','w');
for k = 1:height(normalTable)
    text(normalTable.X_cm(k)+0.7,normalTable.Y_cm(k)+0.7, ...
        char(normalTable.ImuId(k)));
end
hold off;
axis equal;
xlim(displayDomain(1,:));
ylim(displayDomain(2,:));
grid on;
xlabel('x / cm');
ylabel('y / cm');
title('可重构区域内的实测法向量（箭头为 [n_x,n_y]）');

% 在 tiledlayout 与 colorbar 都完成排版后再固定相机。
% 避免 axis vis3d 提前锁定不同数据下的自动 CameraViewAngle。
drawnow;
center_cm = [mean(displayDomain(1,:)), mean(displayDomain(2,:)), ...
             mean(compareZLim)];
az = cfg.compareAzimuth_deg;
el = cfg.compareElevation_deg;
cameraDirection = [cosd(el)*sind(az), -cosd(el)*cosd(az), sind(el)];
camtarget(ax3,center_cm);
campos(ax3,center_cm + cfg.compareCameraDistance_cm*cameraDirection);
camup(ax3,[0 0 1]);
camva(ax3,cfg.compareCameraViewAngle_deg);
camproj(ax3,'orthographic');
drawnow;

if exist('exportgraphics','file') == 2
    exportgraphics(fig,fullfile(thisDir,'imu_film_reconstruction.png'), ...
        'Resolution',300,'BackgroundColor','white');
else
    print(fig,fullfile(thisDir,'imu_film_reconstruction.png'),'-dpng','-r300');
end
save(fullfile(thisDir,'imu_film_reconstruction.mat'), ...
    'cfg','panel','sensorX','sensorY','imuIdMap','normalMap', ...
    'sampleSummary','normalTable','result');

fprintf('\n完成。法向量模式：%s；曲面模型：%s。\n',cfg.normalMode,cfg.surfaceModel);
fprintf('当前显示区域：x = %.1f..%.1f cm，y = %.1f..%.1f cm。\n', ...
    displayDomain(1,1),displayDomain(1,2), ...
    displayDomain(2,1),displayDomain(2,2));
fprintf('显示区域尺寸：%.1f cm x %.1f cm。\n', ...
    diff(displayDomain(1,:)),diff(displayDomain(2,:)));
fprintf('实际重构高度最小值：%.3f cm，最大值：%.3f cm，峰谷差：%.3f cm。\n', ...
    zMinimum_cm, zMaximum_cm, zMaximum_cm-zMinimum_cm);
fprintf('三维绘图比例：X:Y:Z = 1:1:1（cm，不夸大高度）。\n');
if isfield(result,'cornerResidual_cm')
    fprintf('四角高度最大残差：%.4f cm。\n',max(abs(result.cornerResidual_cm)));
end
fprintf('结果已保存为 imu_film_reconstruction.mat 和 imu_film_reconstruction.png。\n');

%% ========================= 局部函数 ================================
function data = readImuQuaternionCsv(csvPath,quaternionOrder)
if ~isfile(csvPath)
    error('找不到 CSV 文件：%s',csvPath);
end
T = readtable(csvPath,'TextType','string','VariableNamingRule','preserve');
if width(T) < 31
    error('CSV 至少应有 31 列；第 2 列为设备名，第 28..31 列为四元数。');
end
rawQ = T{:,28:31};
if iscell(rawQ), rawQ = str2double(string(rawQ)); else, rawQ = double(rawQ); end
if quaternionOrder == "xyzw"
    rawQ = rawQ(:,[4 1 2 3]);
elseif quaternionOrder ~= "wxyz"
    error('cfg.quaternionOrder 必须为 "wxyz" 或 "xyzw"。');
end

deviceText = string(T{:,2});
deviceId = strings(height(T),1);
for k = 1:height(T)
    tok = regexp(char(deviceText(k)),'(\d{2})\s*$','tokens','once');
    if ~isempty(tok), deviceId(k) = string(tok{1}); end
end
good = all(isfinite(rawQ),2) & vecnorm(rawQ,2,2) > 1e-8 & strlength(deviceId) > 0;
data = struct('id',deviceId(good),'q',rawQ(good,:));
end

function q = quaternionRowsForId(data,id)
q = data.q(data.id == id,:);
if isempty(q)
    error('CSV 中未找到 %s 号 IMU。请核对设备名末尾两位及 imuIdMap。',id);
end
end

function qOut = takeSamples(qIn,n,whichEnd)
if strcmp(whichEnd,'all')
    qOut = qIn;
    return;
end
nUse = min(n,size(qIn,1));
if nUse < n
    warning('某个 IMU 只有 %d 条有效记录，少于配置的 %d 条。',nUse,n);
end
if strcmp(whichEnd,'first')
    qOut = qIn(1:nUse,:);
elseif strcmp(whichEnd,'last')
    qOut = qIn(end-nUse+1:end,:);
else
    error('未知的样本选择方式。');
end
end

function qMean = meanQuaternion(q)
q = q ./ vecnorm(q,2,2);
q(q*q(1,:)' < 0,:) = -q(q*q(1,:)' < 0,:); % 消除 q 与 -q 的等价号
[V,D] = eig(q.'*q);
[~,idx] = max(diag(D));
qMean = V(:,idx).';
if qMean(1) < 0, qMean = -qMean; end
end

function sDeg = quaternionAngularStd(q,qMean)
q = q ./ vecnorm(q,2,2);
d = min(1,max(-1,abs(q*qMean.')));
sDeg = std(2*acosd(d));
end

function n = relativeNormal(qReference,qCurrent,convention)
R0 = quatWxyzToRotm(qReference);
R1 = quatWxyzToRotm(qCurrent);
if convention == "bodyToWorld"
    Rrelative = R0.'*R1;
elseif convention == "worldToBody"
    Rrelative = R0*R1.';
else
    error('cfg.quaternionConvention 必须为 "bodyToWorld" 或 "worldToBody"。');
end
n = Rrelative*[0;0;1];
n = n/norm(n);
end

function n = absoluteNormal(q,convention)
% 取 IMU 本地 +z 轴（薄膜外法线）在公共世界坐标中的方向。
R = quatWxyzToRotm(q);
if convention == "bodyToWorld"
    n = R*[0;0;1];
elseif convention == "worldToBody"
    n = R.'*[0;0;1];
else
    error('cfg.quaternionConvention 必须为 "bodyToWorld" 或 "worldToBody"。');
end
n = n/norm(n);
end

function result = fitFixedCornerParaboloid(sensorX,sensorY,normalMap,panel,cfg)
% z(u,v)=a*u^2+b*v^2+c*u*v+d*u+e*v+f，坐标和高度单位为 cm，u/v 均归一化到 [-1,1]。
% 用实测法向量提供坡度约束，用四角同高提供完整薄膜的边界约束。
sx = panel.Lx/2;  sy = panel.Ly/2;
cx = sx;          cy = sy;
M = numel(sensorX); N = numel(sensorY);
rows = zeros(2*M*N+4,6);
rhs = zeros(2*M*N+4,1);
row = 0;

for j = 1:N
    for i = 1:M
        n = reshape(normalMap(i,j,:),3,1);
        p = -n(1)/n(3);  % dz/dx
        q = -n(2)/n(3);  % dz/dy
        u = (sensorX(i)-cx)/sx;
        v = (sensorY(j)-cy)/sy;
        w = sqrt(cfg.weights(i,j));

        row = row+1;
        rows(row,:) = w*[2*u/sx, 0, v/sx, 1/sx, 0, 0];
        rhs(row) = w*p;
        row = row+1;
        rows(row,:) = w*[0, 2*v/sy, u/sy, 0, 1/sy, 0];
        rhs(row) = w*q;
    end
end

cornerXY = [0 0; panel.Lx 0; 0 panel.Ly; panel.Lx panel.Ly];
if ~isequal(size(cfg.cornerHeights_cm),[4,1])
    error('cfg.cornerHeights_cm 必须是 [左下;右下;左上;右上] 的 4x1 向量。');
end
for k = 1:4
    u = (cornerXY(k,1)-cx)/sx;
    v = (cornerXY(k,2)-cy)/sy;
    phi = [u^2, v^2, u*v, u, v, 1];
    row = row+1;
    rows(row,:) = cfg.cornerWeight/cfg.heightConstraintScale_cm*phi;
    rhs(row) = cfg.cornerWeight/cfg.heightConstraintScale_cm*cfg.cornerHeights_cm(k);
end

theta = rows(1:row,:)\rhs(1:row);
xv = linspace(0,panel.Lx,cfg.evalNx);
yv = linspace(0,panel.Ly,cfg.evalNy);
[X,Y] = ndgrid(xv,yv);
[Z,dZdx,dZdy] = evaluateParaboloid(theta,X,Y,cx,cy,sx,sy);

[Xs,Ys] = ndgrid(sensorX,sensorY);
[Zsensor,~,~] = evaluateParaboloid(theta,Xs,Ys,cx,cy,sx,sy);
cornerZ = zeros(4,1);
for k = 1:4
    [cornerZ(k),~,~] = evaluateParaboloid(theta,cornerXY(k,1),cornerXY(k,2),cx,cy,sx,sy);
end
ng = cat(3,-dZdx,-dZdy,ones(size(Z)));
ng = ng./sqrt(sum(ng.^2,3));

result = struct('X',X,'Y',Y,'Z',Z,'dZdx',dZdx,'dZdy',dZdy, ...
    'normalGrid',ng,'Zsensor',Zsensor,'normalMap',normalMap, ...
    'sensorX',sensorX,'sensorY',sensorY,'theta',theta, ...
    'cornerXY',cornerXY,'cornerZ_cm',cornerZ, ...
    'cornerResidual_cm',cornerZ-cfg.cornerHeights_cm, ...
    'model','fixedCornersParaboloid','options',cfg);
end

function [Z,dZdx,dZdy] = evaluateParaboloid(theta,X,Y,cx,cy,sx,sy)
u = (X-cx)/sx;
v = (Y-cy)/sy;
Z = theta(1)*u.^2 + theta(2)*v.^2 + theta(3)*u.*v + ...
    theta(4)*u + theta(5)*v + theta(6);
dZdx = (2*theta(1)*u + theta(3)*v + theta(4))/sx;
dZdy = (2*theta(2)*v + theta(3)*u + theta(5))/sy;
end

function R = quatWxyzToRotm(q)
q = q(:).'/norm(q);
w = q(1); x = q(2); y = q(3); z = q(4);
R = [1-2*(y^2+z^2), 2*(x*y-z*w),     2*(x*z+y*w); ...
     2*(x*y+z*w),     1-2*(x^2+z^2), 2*(y*z-x*w); ...
     2*(x*z-y*w),     2*(y*z+x*w),   1-2*(x^2+y^2)];
end

