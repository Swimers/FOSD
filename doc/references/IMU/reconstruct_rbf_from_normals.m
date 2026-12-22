function result = reconstruct_rbf_from_normals(sensorX,sensorY,normalData,panel,opts)
% 以高斯径向基函数（RBF）从稀疏 IMU 法向量重构完整薄膜。
% 这是工程增强法，不是 Yamaura 等论文中的均匀双二次 B 样条方法。
%
% 曲面形式：z(x,y)=a0+a1*xn+a2*yn+sum_k c_k exp(-r_k^2/(2*sigma^2))。
% 以 IMU 处的 dz/dx=-nx/nz、dz/dy=-ny/nz 为主要观测，并加入四角
% 高度约束。因此它可表达比 4x2 论文 B 样条更多的局部起伏，但没有
% 新增测量信息；sigma 和 ridge 必须据法向量残差谨慎调整。

if nargin < 5 || isempty(opts), opts = struct(); end
M = numel(sensorX); N = numel(sensorY);
defaults = struct('sigma_m',12e-3,'ridge',0.02,'weights',ones(M,N), ...
    'nzMin',0.10,'cornerHeights_m',zeros(4,1),'cornerWeight',5, ...
    'heightScale_m',20e-3,'evalNx',181,'evalNy',123, ...
    'useBoxHeightConstraint',false,'boxCenterXY_m',[panel.Lx/2 panel.Ly/2], ...
    'boxHeight_m',0,'boxHeightWeight',3);
fn = fieldnames(defaults);
for k = 1:numel(fn)
    if ~isfield(opts,fn{k}) || isempty(opts.(fn{k}))
        opts.(fn{k}) = defaults.(fn{k});
    end
end

assert(isequal(size(normalData),[M,N,3]),'normalData 必须是 MxNx3。');
assert(isequal(size(opts.weights),[M,N]),'opts.weights 必须是 MxN。');
assert(opts.sigma_m>0 && opts.heightScale_m>0,'sigma_m、heightScale_m 必须为正。');
assert(isequal(size(opts.cornerHeights_m),[4,1]), ...
    'cornerHeights_m 必须为 [左下;右下;左上;右上] 的 4x1 向量。');

[Xs,Ys] = ndgrid(sensorX,sensorY);
cx = Xs(:); cy = Ys(:); nCenter = numel(cx);
normalMap = double(normalData);
nx = normalMap(:,:,1); ny = normalMap(:,:,2); nz = normalMap(:,:,3);
nn = sqrt(nx.^2+ny.^2+nz.^2);
valid = isfinite(nn) & nn>eps & opts.weights>0 & abs(nz)>=opts.nzMin;
nx(valid) = nx(valid)./nn(valid);
ny(valid) = ny(valid)./nn(valid);
nz(valid) = nz(valid)./nn(valid);
if nnz(valid) < 4, error('有效且非竖直的法向量过少，无法进行 RBF 重构。'); end

% 用无量纲未知量 u=z/heightScale 求解，使高度和坡度约束数值量级一致。
nUnknown = 3+nCenter;
A = zeros(0,nUnknown); b = zeros(0,1);
for j = 1:N
    for i = 1:M
        if ~valid(i,j), continue; end
        [~,Bx,By] = rbfBasis(sensorX(i),sensorY(j),cx,cy,panel,opts.sigma_m);
        w = sqrt(opts.weights(i,j));
        A(end+1,:) = w*opts.heightScale_m*Bx; %#ok<AGROW>
        b(end+1,1) = w*(-nx(i,j)/nz(i,j)); %#ok<AGROW>
        A(end+1,:) = w*opts.heightScale_m*By; %#ok<AGROW>
        b(end+1,1) = w*(-ny(i,j)/nz(i,j)); %#ok<AGROW>
    end
end

cornerXY = [0 0; panel.Lx 0; 0 panel.Ly; panel.Lx panel.Ly];
for k = 1:4
    [B,~,~] = rbfBasis(cornerXY(k,1),cornerXY(k,2),cx,cy,panel,opts.sigma_m);
    w = sqrt(opts.cornerWeight);
    A(end+1,:) = w*B; %#ok<AGROW>
    b(end+1,1) = w*opts.cornerHeights_m(k)/opts.heightScale_m; %#ok<AGROW>
end
if opts.useBoxHeightConstraint
    [B,~,~] = rbfBasis(opts.boxCenterXY_m(1),opts.boxCenterXY_m(2),cx,cy,panel,opts.sigma_m);
    w = sqrt(opts.boxHeightWeight);
    A(end+1,:) = w*B; %#ok<AGROW>
    b(end+1,1) = w*opts.boxHeight_m/opts.heightScale_m; %#ok<AGROW>
end

% 仅轻微抑制局部 RBF 系数，不抑制平面项；过大时会重新退化成大尺度碗面。
R = diag([0 0 0 ones(1,nCenter)]);
u = (A.'*A + opts.ridge*R) \ (A.'*b);
theta = opts.heightScale_m*u;

xv = linspace(0,panel.Lx,opts.evalNx);
yv = linspace(0,panel.Ly,opts.evalNy);
[X,Y] = ndgrid(xv,yv);
[B,Bx,By] = rbfBasis(X,Y,cx,cy,panel,opts.sigma_m);
Z = reshape(B*u*opts.heightScale_m,size(X));
dZdx = reshape(Bx*u*opts.heightScale_m,size(X));
dZdy = reshape(By*u*opts.heightScale_m,size(X));

[Bs,Bxs,Bys] = rbfBasis(Xs,Ys,cx,cy,panel,opts.sigma_m);
Zsensor = reshape(Bs*u*opts.heightScale_m,[M,N]);
predX = reshape(Bxs*u*opts.heightScale_m,[M,N]);
predY = reshape(Bys*u*opts.heightScale_m,[M,N]);
predNormal = cat(3,-predX,-predY,ones(M,N));
predLength = sqrt(sum(predNormal.^2,3));
for k = 1:3
    predNormal(:,:,k) = predNormal(:,:,k)./predLength;
end
dotProduct = sum(predNormal.*normalMap,3)./max(nn,eps);
dotProduct = min(1,max(-1,dotProduct));
angularResidual = nan(M,N);
angularResidual(valid) = acosd(dotProduct(valid));

[Bc,~,~] = rbfBasis(cornerXY(:,1),cornerXY(:,2),cx,cy,panel,opts.sigma_m);
cornerZ = Bc*u*opts.heightScale_m;
areaDensity = sqrt(1+dZdx.^2+dZdy.^2);
projectedArea = panel.Lx*panel.Ly;
surfaceArea = trapz(xv,trapz(yv,areaDensity,2),1);
normalGrid = cat(3,-dZdx,-dZdy,ones(size(Z)));
normalLength = sqrt(sum(normalGrid.^2,3));
for k = 1:3
    normalGrid(:,:,k) = normalGrid(:,:,k)./normalLength;
end

result = struct('X',X,'Y',Y,'Z',Z,'dZdx',dZdx,'dZdy',dZdy, ...
    'normalGrid',normalGrid,'Zsensor',Zsensor,'normalMap',normalMap, ...
    'validMask',valid,'predictedNormalAtImu',predNormal, ...
    'normalAngularResidual_deg',angularResidual,'theta_m',theta, ...
    'rbfCentersXY_m',[cx cy],'sigma_m',opts.sigma_m, ...
    'cornerZ_m',cornerZ,'cornerResidual_m',cornerZ-opts.cornerHeights_m, ...
    'projectedArea_m2',projectedArea,'surfaceArea_m2',surfaceArea, ...
    'areaIncreasePercent',(surfaceArea/projectedArea-1)*100, ...
    'model','rbfGradientFullPanel','options',opts);
end

function [B,Bx,By] = rbfBasis(x,y,cx,cy,panel,sigma)
% 输入 x、y 可为同尺寸数组或同长度列向量；输出每行对应一个位置。
xv = x(:); yv = y(:);
sx = panel.Lx/2; sy = panel.Ly/2;
xn = (xv-panel.Lx/2)/sx;
yn = (yv-panel.Ly/2)/sy;
dx = xv-cx.'; dy = yv-cy.';
phi = exp(-(dx.^2+dy.^2)/(2*sigma^2));
B = [ones(numel(xv),1), xn, yn, phi];
Bx = [zeros(numel(xv),1), ones(numel(xv),1)/sx, zeros(numel(xv),1), ...
      phi.*(-dx/sigma^2)];
By = [zeros(numel(xv),1), zeros(numel(xv),1), ones(numel(xv),1)/sy, ...
      phi.*(-dy/sigma^2)];
end
