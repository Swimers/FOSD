function result = reconstruct_bspline_paper_from_normals(M,N,normalMap,dx,dy,opts)
% RECONSTRUCT_BSPLINE_PAPER_FROM_NORMALS
% 在缺少用户原版外部求解器的情况下，提供独立且可阅读的2015论文实现。
% 这个文件不是声称恢复了用户电脑里未提供的同名函数源码！
%
% 论文: Yamaura et al., Computer-Aided Design 63 (2015) 129-140.
% Eq.(3),(4),(10)-(15) 均匀双二次B样条；Eq.(17)近竖直法向退化处理；
% Eq.(19)-(20)可选薄板公平能量近似，用高斯积分数值构建。
%
% 参数:
%   M,N: normalMap(i,j,:)布局，必须是正偶数且至少4x2或2x4。
%   normalMap: M x N x 3，每个像素中心单位法向（世界系+z）。
%   dx,dy: 每个像素实际间距，cm。
%   opts: lambda, z0, xOrigin, yOrigin, weights, nzMin, evalPerPixel,
%         anchorMode('firstIMU'/'paperCorner')等。
%
% 返回结构与用户533行原始主脚本要求兼容:
%   .X,.Y,.Z,.Zsensor,.domainXY,.normalGrid,.dZdx,.dZdy。
%
% 注：原2015脚本保留原文、未修改字节；本文件为缺失核心的替代实现。
if nargin<6 || isempty(opts),opts=struct();end
assert(isequal(size(normalMap),[M N 3]),'normalMap尺寸必须是M x N x 3');
assert(mod(M,2)==0 && mod(N,2)==0,'M,N须为正偶数');
assert((M>=4&&N>=2)||(M>=2&&N>=4),'8 IMU方程至少需要4x2或2x4');
assert(isscalar(dx)&&dx>0&&isscalar(dy)&&dy>0,'物理间隔必须为正');
if ~isfield(opts,'lambda'),opts.lambda=0;end
if ~isfield(opts,'z0'),opts.z0=0;end
if ~isfield(opts,'xOrigin'),opts.xOrigin=dx/2;end
if ~isfield(opts,'yOrigin'),opts.yOrigin=dy/2;end
if ~isfield(opts,'weights'),opts.weights=ones(M,N);end
if ~isfield(opts,'nzMin'),opts.nzMin=1e-4;end
if ~isfield(opts,'evalPerPixel'),opts.evalPerPixel=18;end
if ~isfield(opts,'anchorMode'),opts.anchorMode='firstIMU';end
if any(opts.weights(:)<0),error('weights不能有负数');end

modl=struct();modl.M=M;modl.N=N;modl.dx=dx;modl.dy=dy;
modl.nControlU=M/2+2;
modl.nControlV=N/2+2;
modl.domainXY=[opts.xOrigin-dx/2,opts.xOrigin+(M-0.5)*dx;...
               opts.yOrigin-dy/2,opts.yOrigin+(N-0.5)*dy];
numC=modl.nControlU*modl.nControlV;
[us,vs]=ndgrid(opts.xOrigin+(0:M-1)*dx,opts.yOrigin+(0:N-1)*dy);
[~,~,~,~,Dx,Dy]=bspline2015_evaluate(modl,us,vs);
% 单位缩放：论文给定的A矩阵对应无量纲像素坐标的导数，所以
% 直接以 dx*dZ/dx 和 dy*dZ/dy 组成A，右侧为 dx*(-nx/nz) 等。
% 这样法向数据相同、dx/dy实际改变时，重构形状也随长度尺度改变。
A=zeros(2*M*N,numC);rhs=zeros(2*M*N,1);
nGood=0;nDegenerate=0;row=0;
for j=1:N
    for i=1:M
        ix=sub2ind([M N],i,j);
        n=squeeze(normalMap(i,j,:));
        if any(~isfinite(n)) || norm(n)<1e-10 || opts.weights(i,j)<=0
            continue;
        end
        n=n/norm(n);w=sqrt(opts.weights(i,j));
        if abs(n(3)) >= opts.nzMin
            row=row+1;A(row,:)=w*dx*Dx(ix,:);rhs(row)=-w*dx*n(1)/n(3);
            row=row+1;A(row,:)=w*dy*Dy(ix,:);rhs(row)=-w*dy*n(2)/n(3);
            nGood=nGood+1;
        else
            % 垂直切平面退化时，根据论文Eq.(17)仅保留法向的xy方向比值关系。
            % n_y * z_x - n_x * z_y = 0；没有擅自做奇异除法。
            row=row+1;
            A(row,:)=w*(n(2)*Dx(ix,:)-n(1)*Dy(ix,:))*min(dx,dy);
            rhs(row)=0;nDegenerate=nDegenerate+1;
        end
    end
end
A=A(1:row,:);rhs=rhs(1:row);
if row==0,error('没有可用法向数据');end

% 论文Sec 3.2必须规定绝对高度的平移零点：
% firstIMU表示将50号IMU所在位置的高度设为0（与你原脚本注释一致）；
% paperCorner表示将计算域左下角的高度设为z0（严格对应原论文的边界锚）。
if strcmpi(opts.anchorMode,'paperCorner')
    au=modl.domainXY(1,1);av=modl.domainXY(2,1);
elseif strcmpi(opts.anchorMode,'firstIMU')
    au=opts.xOrigin;av=opts.yOrigin;
else
    error('anchorMode必须为firstIMU或paperCorner');
end
[~,~,~,Panchor]=bspline2015_evaluate(modl,au,av);

% 公平项：论文Eq.(19)为 \int (z_uu^2+2*z_uv^2+z_vv^2)du dv。
% 这里用3点Gauss-Legendre在每个完整patch上构造平方根矩阵F，使
% F'*F近似上述积分（导数用【像素坐标】避免改单位引起lambda含义改变）。
% 当opts.lambda=0时与原始无fairing论文模型一致。
F=zeros(0,numC);
if opts.lambda>0
    g=[-sqrt(3/5),0,sqrt(3/5)];
    gw=[5/9,8/9,5/9];
    F=zeros(3*(M/2)*(N/2)*numel(g)^2,numC);
    fr=0;
    for py=1:N/2
        for px=1:M/2
            for a=1:numel(g)
                for b=1:numel(g)
                    uq=modl.domainXY(1,1)+(2*(px-1)+1+g(a))*dx;
                    vq=modl.domainXY(2,1)+(2*(py-1)+1+g(b))*dy;
                    [~,~,~,~,~,~,Dxx,Dxy,Dyy]=bspline2015_evaluate(modl,uq,vq);
                    wroot=sqrt(gw(a)*gw(b)); % du_pixel*dv_pixel/dgdu/dgdv=1
                    fr=fr+1;F(fr,:)=wroot*dx^2*Dxx;
                    fr=fr+1;F(fr,:)=wroot*sqrt(2)*dx*dy*Dxy;
                    fr=fr+1;F(fr,:)=wroot*dy^2*Dyy;
                end
            end
        end
    end
end

% 固定高度只用于解除平移规范，不用巨大权重污染曲面坡度：
% 先求满足控制点和为0规范的无锚最小二乘，再整体平移到所需高度。
if opts.lambda>0
    W=[A;sqrt(opts.lambda)*F];b=[rhs;zeros(size(F,1),1)];
else
    W=A;b=rhs;
end
% B样条常数场为全1控制向量。使用控制点和为0规范求可识别的坡度，
% 然后整体平移，以满足用户指定的高度锚点；这与直接约束高度等价。
h0=zeros(numC,1);
C=W(:,1:end-1)-W(:,end)*ones(1,numC-1);
if rank(C)<numC-1
    warning('2015 B样条的约束矩阵除去高度自由度后仍秩亏，使用最小范数解。');
end
h0(1:end-1)=C\b; h0(end)=-sum(h0(1:end-1));
% 上述消除方法使各控制点之和为0；由于C=A(:,1:end-1)-A(:,end)，
% 严格的参数化应令h(end)=-sum(h(1:end-1))，A*h=C*h(1:end-1)。
% 通过B样条分割统一性，平移所有控制点只改变常数高度。
h=h0+(opts.z0-Panchor*h0)*ones(numC,1);
modl.h=h;

npx=max(3,round(M*opts.evalPerPixel)+1);
npy=max(3,round(N*opts.evalPerPixel)+1);
[X,Y]=ndgrid(linspace(modl.domainXY(1,1),modl.domainXY(1,2),npx),...
             linspace(modl.domainXY(2,1),modl.domainXY(2,2),npy));
[Z,Zx,Zy]=bspline2015_evaluate(modl,X,Y);
[Zs,Zsx,Zsy]=bspline2015_evaluate(modl,us,vs);
nFit=cat(3,-Zsx,-Zsy,ones(size(Zsx)));
nFit=nFit./sqrt(sum(nFit.^2,3));
err=zeros(M,N);
for j=1:N
    for i=1:M
        v=squeeze(normalMap(i,j,:)).';v=v/norm(v);
        err(i,j)=acosd(max(-1,min(1,sum(v.*squeeze(nFit(i,j,:)).'))));
    end
end
nGrid=cat(3,-Zx,-Zy,ones(size(Z)));
nGrid=nGrid./sqrt(sum(nGrid.^2,3));
result=struct('X',X,'Y',Y,'Z',Z,'Zsensor',Zs,'dZdx',Zx,'dZdy',Zy,...
              'normalGrid',nGrid,'normalAtSensor',nFit,...
              'sensorNormalError_deg',err,'normalRMSE_deg',sqrt(mean(err(:).^2)),...
              'domainXY',modl.domainXY,'controlHeights_cm',h,...
              'nControlU',modl.nControlU,'nControlV',modl.nControlV,...
              'model',modl,'options',opts,'linearRank',rank(C),...
              'numSlopeRows',row,'numRegularNormals',nGood,...
              'numNearVerticalNormals',nDegenerate,...
              'note','独立2015论文方程实现；不声称与未上传的原外部求解器逐行相同');
end
