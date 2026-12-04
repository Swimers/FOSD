%% demo_imu_bspline_reconstruction_multi_query.m
% 分布式 IMU / 法向量驱动的 B 样条曲面重构演示
% 新增功能：一次输入多个物理坐标 (x,y)，批量查询对应的重构高度 z
%
% 使用要求：
%   请将 reconstruct_bspline_from_normals.m 与本程序放在同一个 MATLAB 文件夹中

clear; clc; close all;

%% 1. 用户输入
% 固定实际面板尺寸
Lx_target = 3.3;     % x方向长度，m
Ly_target = 2.7;     % y方向长度，m
M = 8;               % x 方向法向/IMU 测点数
N = 8;               % y 方向法向/IMU 测点数
% 根据数量自动计算相邻 IMU 间距
dx = Lx_target/(M-1);
dy = Ly_target/(N-1)
sigmaAngleDeg = 0.01; % 等效姿态角随机噪声，deg
rng(2);

%% 2. 构造真值曲面：整体倾斜 + 局部形变
x=(0:M-1)*dx;
y=(0:N-1)*dy;
[Xs,Ys]=ndgrid(x,y);

Lx=max(x);
Ly=max(y);

A1=0.012;
A2=-0.007;

sx1=0.48;
sy1=0.42;

sx2=0.55;
sy2=0.50;

x1=0.63*Lx;
y1=0.56*Ly;

x2=0.28*Lx;
y2=0.30*Ly;

G1=exp(-((Xs-x1).^2/(2*sx1^2)+(Ys-y1).^2/(2*sy1^2)));
G2=exp(-((Xs-x2).^2/(2*sx2^2)+(Ys-y2).^2/(2*sy2^2)));

ZtrueSensor=0.006*Xs-0.004*Ys+A1*G1+A2*G2;

dZdx=0.006 ...
    + A1*G1.*(-(Xs-x1)/(sx1^2)) ...
    + A2*G2.*(-(Xs-x2)/(sx2^2));

dZdy=-0.004 ...
    + A1*G1.*(-(Ys-y1)/(sy1^2)) ...
    + A2*G2.*(-(Ys-y2)/(sy2^2));

z0=ZtrueSensor(1,1);
ZtrueSensor=ZtrueSensor-z0;

%% 3. 梯度转法向量，并加入等效 IMU 姿态角噪声
sigmaSlope=deg2rad(sigmaAngleDeg);

pMeas=dZdx+sigmaSlope*randn(M,N);
qMeas=dZdy+sigmaSlope*randn(M,N);

normalMap=cat(3,-pMeas,-qMeas,ones(M,N));

nn=sqrt(sum(normalMap.^2,3));

for k=1:3
    normalMap(:,:,k)=normalMap(:,:,k)./nn;
end

%% 4. B 样条曲面重构
opts=struct();

opts.lambda=1e-3;
opts.anchorHeight=0;
opts.anchorIJ=[1,1];
opts.anchorWeight=1e6;
opts.nzMin=0.05;
opts.evalPerPixel=18;

result=reconstruct_bspline_from_normals( ...
    M,N,normalMap,dx,dy,opts);

%% 5. 计算真值曲面以及整体重构误差
Xq=result.X;
Yq=result.Y;

G1q=exp(-((Xq-x1).^2/(2*sx1^2)+(Yq-y1).^2/(2*sy1^2)));
G2q=exp(-((Xq-x2).^2/(2*sx2^2)+(Yq-y2).^2/(2*sy2^2)));

Ztrue=0.006*Xq ...
    -0.004*Yq ...
    +A1*G1q ...
    +A2*G2q ...
    -z0;

Zerr=result.Z-Ztrue;

rmse_mm=sqrt(mean(Zerr(:).^2))*1000;
max_mm=max(abs(Zerr(:)))*1000;

fprintf('\n========== B 样条曲面重构结果 ==========\n');
fprintf('x方向测点数 M = %d\n',M);
fprintf('y方向测点数 N = %d\n',N);
fprintf('Patch 数量 = %d × %d\n',result.numPatch(1),result.numPatch(2));
fprintf('控制点数量 = %d\n',result.numControl);
fprintf('等效姿态角噪声 = %.4f deg\n',sigmaAngleDeg);
fprintf('高度 RMSE = %.4f mm\n',rmse_mm);
fprintf('最大绝对误差 = %.4f mm\n',max_mm);
fprintf('========================================\n');

%% 6. 批量输入多个坐标并查询对应高度
fprintf('\n========== 批量指定坐标高度查询 ==========\n');
fprintf('x 坐标有效范围：0 <= x <= %.6f m\n',Lx);
fprintf('y 坐标有效范围：0 <= y <= %.6f m\n',Ly);
fprintf('\n请一次输入多个坐标，格式为 N×2 矩阵：\n');
fprintf('例如：[0.5 0.6; 1.2 1.5; 2.8 2.0]\n');
fprintf('每一行表示一个查询点 [x y]。\n\n');

query_points = input('请输入查询坐标矩阵 [x y; x y; ...]：');

if isempty(query_points) || ...
   ~isnumeric(query_points) || ...
   size(query_points,2) ~= 2 || ...
   any(~isfinite(query_points(:)))
    error('请输入有限数值组成的 N×2 坐标矩阵，例如 [0.5 0.6; 1.2 1.5]。');
end

x_query = query_points(:,1);
y_query = query_points(:,2);

outOfRange = ...
    x_query < 0 | x_query > Lx | ...
    y_query < 0 | y_query > Ly;

if any(outOfRange)
    badIndex = find(outOfRange);

    fprintf('\n以下查询点超出有效范围：\n');
    fprintf('序号        x / m        y / m\n');

    for ii = 1:numel(badIndex)
        idx = badIndex(ii);
        fprintf('%4d    %10.6f    %10.6f\n', ...
            idx,x_query(idx),y_query(idx));
    end

    error('存在超出当前重构曲面有效范围的查询坐标，请修改后重新运行。');
end

% 批量查询重构高度
z_query = queryHeightFromResult(result,x_query,y_query);

% 仿真情况下计算查询点真实高度
G1_query=exp( ...
    -((x_query-x1).^2/(2*sx1^2) ...
    +(y_query-y1).^2/(2*sy1^2)));

G2_query=exp( ...
    -((x_query-x2).^2/(2*sx2^2) ...
    +(y_query-y2).^2/(2*sy2^2)));

z_true_query= ...
    0.006.*x_query ...
    -0.004.*y_query ...
    +A1.*G1_query ...
    +A2.*G2_query ...
    -z0;

query_error_mm=(z_query-z_true_query)*1000;

numQuery=size(query_points,1);
queryIndex=(1:numQuery).';

queryTable=table( ...
    queryIndex, ...
    x_query, ...
    y_query, ...
    z_query, ...
    z_query*1000, ...
    z_true_query, ...
    z_true_query*1000, ...
    query_error_mm, ...
    'VariableNames', { ...
    'Index', ...
    'X_m', ...
    'Y_m', ...
    'Z_Reconstructed_m', ...
    'Z_Reconstructed_mm', ...
    'Z_True_m', ...
    'Z_True_mm', ...
    'Error_mm'});

fprintf('\n共查询 %d 个坐标点。\n',numQuery);
fprintf('\n查询结果如下：\n\n');
disp(queryTable);

fprintf('序号      x/m         y/m        重构z/mm      真实z/mm      误差/mm\n');
fprintf('---------------------------------------------------------------------\n');

for ii=1:numQuery
    fprintf('%4d   %10.6f  %10.6f  %12.6f  %12.6f  %10.6f\n', ...
        ii, ...
        x_query(ii), ...
        y_query(ii), ...
        z_query(ii)*1000, ...
        z_true_query(ii)*1000, ...
        query_error_mm(ii));
end

fprintf('=====================================================================\n');

%% 7. 绘制曲面重构综合效果图
% 查询点不再绘制到任何图中

fig1=figure( ...
    'Color','w', ...
    'Position',[80,80,1450,850]);

tl=tiledlayout( ...
    2,2, ...
    'TileSpacing','compact', ...
    'Padding','compact');

%% 真值曲面
nexttile;

surf(result.X,result.Y,Ztrue*1000,'EdgeColor','none');

axis tight;
axis vis3d;
view(38,28);
grid on;

xlabel('x / m');
ylabel('y / m');
zlabel('z / mm');

title('真值曲面');

colorbar;
colormap turbo;

%% B 样条重构曲面
nexttile;

surf(result.X,result.Y,result.Z*1000,'EdgeColor','none');

axis tight;
axis vis3d;
view(38,28);
grid on;

xlabel('x / m');
ylabel('y / m');
zlabel('z / mm');

title(sprintf('B 样条重构曲面（RMSE = %.3f mm）',rmse_mm));

colorbar;

%% 输入法向量与重构曲面
nexttile;

surf( ...
    result.X, ...
    result.Y, ...
    result.Z*1000, ...
    'EdgeColor','none', ...
    'FaceAlpha',0.55);

hold on;

scaleXY=0.18;
scaleZ=5.0;

quiver3( ...
    Xs, ...
    Ys, ...
    result.Zsensor*1000, ...
    normalMap(:,:,1)*scaleXY, ...
    normalMap(:,:,2)*scaleXY, ...
    normalMap(:,:,3)*scaleZ, ...
    0, ...
    'k', ...
    'LineWidth',1.0);

hold off;

axis tight;
axis vis3d;
view(38,28);
grid on;

xlabel('x / m');
ylabel('y / m');
zlabel('z / mm');

title('输入法向量与重构曲面');

%% 高度误差分布
nexttile;

imagesc([0,Lx],[0,Ly],Zerr'*1000);

axis xy equal tight;

xlabel('x / m');
ylabel('y / m');

title(sprintf('高度误差 / mm（最大误差 = %.3f mm）',max_mm));

colorbar;

title( ...
    tl, ...
    '分布式法向量驱动的 B 样条曲面重构', ...
    'FontWeight','bold');

%% 8. 单独绘制重构曲面
% 不显示查询点

fig2=figure( ...
    'Color','w', ...
    'Position',[100,100,1000,720]);

surf(result.X,result.Y,result.Z*1000,'EdgeColor','none');

axis tight;
axis vis3d;

view(42,28);
grid on;

xlabel('x / m');
ylabel('y / m');
zlabel('z / mm');

title('B 样条重构曲面');

cb=colorbar;
ylabel(cb,'高度 / mm');

colormap turbo;

%% 9. 单独绘制高度误差分布图
% 不显示查询点

fig3=figure( ...
    'Color','w', ...
    'Position',[100,100,980,680]);

imagesc([0,Lx],[0,Ly],Zerr'*1000);

axis xy equal tight;

xlabel('x / m');
ylabel('y / m');

title(sprintf( ...
    '曲面重构误差：RMSE %.3f mm，最大误差 %.3f mm', ...
    rmse_mm,max_mm));

cb=colorbar;
ylabel(cb,'误差 / mm');

colormap turbo;

%% 10. 保存本次仿真数据
% 如需保存，取消下面注释即可。
%
% save( ...
%     'demo_result_multi_query.mat', ...
%     'M','N','dx','dy','sigmaAngleDeg', ...
%     'normalMap','result','Ztrue','Zerr', ...
%     'rmse_mm','max_mm','query_points','queryTable');

disp('批量坐标高度查询完成。');

%% ================= 局部函数 =================

function zq = queryHeightFromResult(result,xq,yq)

% 根据 result.X、result.Y、result.Z
% 批量查询任意给定物理坐标 (xq,yq) 对应的高度 zq。
%
% xq、yq 可以是标量，也可以是尺寸相同的向量/矩阵。

X=result.X;
Y=result.Y;
Z=result.Z;

if ~isequal(size(xq),size(yq))
    error('xq 和 yq 的尺寸必须一致。');
end

tol=1e-12;

%% 情况 1：ndgrid 形式
if size(X,1)>1 && ...
   size(Y,2)>1 && ...
   max(abs(diff(X(:,1))))>tol && ...
   max(abs(diff(Y(1,:))))>tol

    xv=X(:,1);
    yv=Y(1,:);

    F=griddedInterpolant( ...
        {xv,yv}, ...
        Z, ...
        'linear', ...
        'none');

    zq=F(xq,yq);

%% 情况 2：meshgrid 形式
elseif size(X,2)>1 && ...
       size(Y,1)>1 && ...
       max(abs(diff(X(1,:))))>tol && ...
       max(abs(diff(Y(:,1))))>tol

    xv=X(1,:);
    yv=Y(:,1);

    F=griddedInterpolant( ...
        {yv,xv}, ...
        Z, ...
        'linear', ...
        'none');

    zq=F(yq,xq);

else

    %% 其他非标准网格情况
    F=scatteredInterpolant( ...
        X(:), ...
        Y(:), ...
        Z(:), ...
        'linear', ...
        'none');

    zq=F(xq,yq);

end

zq=reshape(zq,size(xq));

if any(isnan(zq(:)))
    error('部分查询点无法计算高度，请检查输入坐标是否位于有效范围内。');
end

end

%% 300 dpi 图片保存函数
function saveFigure300(fig,filename)

if exist('exportgraphics','file')==2

    exportgraphics( ...
        fig, ...
        filename, ...
        'Resolution',300, ...
        'BackgroundColor','white');

else

    print( ...
        fig, ...
        filename, ...
        '-dpng', ...
        '-r300');

end

end
