function result = reconstruct_bspline_paper_from_normals(M,N,normalData,dx,dy,opts)
% 严格按 Yamaura et al. (CAD 63, 2015), Sec. 3.1--3.4 的均匀双二次
% B 样条法向图重构。M、N 为偶数，法向量位于 MxN 个像素的中心。
%
% 输出曲面参数域：u in [0,M], v in [0,N]；其物理边界相对于最外层
% 法向量中心各外扩半个像素。控制网的 Greville 点还会位于曲面域外，
% 这正是论文所示的“控制点包裹曲面”。
%
% opts.lambda         论文式(20)中 Afair 的权重，默认 0
% opts.z0             论文 Sec. 3.2 的 h(0,0)=z0 高度基准，默认 0
% opts.xOrigin/yOrigin 第一个法向量中心的物理坐标，默认 0
% opts.weights        MxN 法向量权重，默认 1
% opts.nzMin          |nz| 低于此值时采用论文式(17)，默认 1e-6
% opts.evalPerPixel   每个像素的评价数，默认 20

if nargin < 6 || isempty(opts), opts = struct(); end
if ~isfield(opts,'lambda') || isempty(opts.lambda), opts.lambda = 0; end
if ~isfield(opts,'z0') || isempty(opts.z0), opts.z0 = 0; end
if ~isfield(opts,'xOrigin') || isempty(opts.xOrigin), opts.xOrigin = 0; end
if ~isfield(opts,'yOrigin') || isempty(opts.yOrigin), opts.yOrigin = 0; end
if ~isfield(opts,'weights') || isempty(opts.weights), opts.weights = ones(M,N); end
if ~isfield(opts,'nzMin') || isempty(opts.nzMin), opts.nzMin = 1e-6; end
if ~isfield(opts,'evalPerPixel') || isempty(opts.evalPerPixel), opts.evalPerPixel = 20; end

assert(mod(M,2)==0 && mod(N,2)==0 && M>=2 && N>=2, ...
    '论文的均匀 patch 划分要求 M、N 为不小于 2 的偶数。');
assert(dx>0 && dy>0,'dx、dy 必须为正。');
assert(isequal(size(opts.weights),[M,N]),'opts.weights 必须为 MxN。');

if ndims(normalData)==3
    assert(isequal(size(normalData),[M,N,3]),'normalData 必须为 MxNx3。');
    normalMap = double(normalData);
elseif ismatrix(normalData) && isequal(size(normalData),[M*N,3])
    normalMap = reshape(double(normalData),[M,N,3]);
else
    error('normalData 必须为 MxNx3 或 (M*N)x3。');
end

nx = normalMap(:,:,1); ny = normalMap(:,:,2); nz = normalMap(:,:,3);
nn = sqrt(nx.^2+ny.^2+nz.^2);
valid = isfinite(nn) & nn>eps & isfinite(nx) & isfinite(ny) & isfinite(nz) ...
    & opts.weights>0;
nx(valid)=nx(valid)./nn(valid); ny(valid)=ny(valid)./nn(valid); nz(valid)=nz(valid)./nn(valid);
if nnz(valid)<4, error('有效法向量过少。'); end

% 论文：M x N 像素 -> (M/2+2) x (N/2+2) 个控制高度。
nPu = M/2; nPv = N/2; nCu = nPu+2; nCv = nPv+2; nC = nCu*nCv;
maxRows = 2*nnz(valid); maxNnz = 9*maxRows;
I = zeros(maxNnz,1); J = I; V = I; b = zeros(maxRows,1);
row = 0; ptr = 0;

for j = 1:N
    for i = 1:M
        if ~valid(i,j), continue; end
        pu = floor((i-1)/2)+1; pv = floor((j-1)/2)+1;
        u = 0.5 + mod(i-1,2); v = 0.5 + mod(j-1,2);
        [Nu,dNu] = quadBasis(u); [Nv,dNv] = quadBasis(v);
        cu = zeros(9,1); cv = zeros(9,1); idx = zeros(9,1); k = 0;
        for bv = 0:2
            for au = 0:2
                k = k+1;
                idx(k) = sub2ind([nCu,nCv],pu+au,pv+bv);
                cu(k) = dNu(au+1)*Nv(bv+1);
                cv(k) = Nu(au+1)*dNv(bv+1);
            end
        end
        w = sqrt(opts.weights(i,j));
        if abs(nz(i,j)) >= opts.nzMin
            % 论文式(13)--(15)，并按 Sec. 3.2 以物理像素尺寸缩放 b。
            row=row+1; q=ptr+(1:9); I(q)=row; J(q)=idx; V(q)=w*cu; ptr=ptr+9;
            b(row)=w*dx*(-nx(i,j)/nz(i,j));
            row=row+1; q=ptr+(1:9); I(q)=row; J(q)=idx; V(q)=w*cv; ptr=ptr+9;
            b(row)=w*dy*(-ny(i,j)/nz(i,j));
        else
            % 论文式(17)：法向量近似平行于 xy 平面时只保留一条关系。
            row=row+1; q=ptr+(1:9); I(q)=row; J(q)=idx;
            V(q)=w*(ny(i,j)*cu-nx(i,j)*cv); ptr=ptr+9;
            b(row)=0;
        end
    end
end
A = sparse(I(1:ptr),J(1:ptr),V(1:ptr),row,nC);
b = b(1:row);

% 论文 Sec. 3.2：h(0,0)=(h00+h01+h10+h11)/4=z0。
% 以 KKT 形式强制该高度基准，避免它作为软权重影响法向量最小二乘。
C = sparse(1,nC);
C([sub2ind([nCu,nCv],1,1), sub2ind([nCu,nCv],2,1), ...
   sub2ind([nCu,nCv],1,2), sub2ind([nCu,nCv],2,2)]) = 1;

Afair = paperFairingEnergy(nPu,nPv,nCu,nCv);
K = A.'*A + opts.lambda*Afair;
sol = [K, C.'; C, sparse(1,1)] \ [A.'*b; 4*opts.z0];
h = sol(1:nC);
H = reshape(h,[nCu,nCv]);

% 论文的曲面域为像素边界 [0,M]x[0,N]，不是仅在像素中心间评价。
nEU = max(40,round(M*opts.evalPerPixel)+1);
nEV = max(40,round(N*opts.evalPerPixel)+1);
[U,Vg] = ndgrid(linspace(0,M,nEU),linspace(0,N,nEV));
[Z,dU,dV] = evaluateSurface(H,U,Vg,nPu,nPv);
X = opts.xOrigin + (U-0.5)*dx;
Y = opts.yOrigin + (Vg-0.5)*dy;
dZdx = dU/dx; dZdy = dV/dy;
normalGrid = cat(3,-dZdx,-dZdy,ones(size(Z)));
normalLength = sqrt(sum(normalGrid.^2,3));
for k=1:3
    normalGrid(:,:,k) = normalGrid(:,:,k)./normalLength;
end

[Us,Vs] = ndgrid(0.5:1:M-0.5,0.5:1:N-0.5);
[Zsensor,~,~] = evaluateSurface(H,Us,Vs,nPu,nPv);
controlU = -1:2:(M+1); controlV = -1:2:(N+1);
[CU,CV] = ndgrid(controlU,controlV);
controlX = opts.xOrigin+(CU-0.5)*dx;
controlY = opts.yOrigin+(CV-0.5)*dy;

result = struct('H',H,'A',A,'b',b,'Afair',Afair,'X',X,'Y',Y,'Z',Z, ...
    'dZdx',dZdx,'dZdy',dZdy,'normalGrid',normalGrid,'Zsensor',Zsensor, ...
    'normalMap',cat(3,nx,ny,nz),'validMask',valid,'numControl',nC, ...
    'numPatch',[nPu,nPv],'controlU',CU,'controlV',CV, ...
    'controlX',controlX,'controlY',controlY,'controlZ',H, ...
    'domainXY',[min(X(:)),max(X(:));min(Y(:)),max(Y(:))], ...
    'boundaryHeight',opts.z0,'options',opts, ...
    'model','paperUniformBiQuadraticBspline');
end

function [Z,dU,dV] = evaluateSurface(H,U,Vg,nPu,nPv)
Z=zeros(size(U)); dU=Z; dV=Z;
for jj=1:size(U,2)
    for ii=1:size(U,1)
        ug=U(ii,jj); vg=Vg(ii,jj);
        pu=min(max(floor(ug/2)+1,1),nPu);
        pv=min(max(floor(vg/2)+1,1),nPv);
        ul=ug-2*(pu-1); vl=vg-2*(pv-1);
        [Nu,dNu]=quadBasis(ul); [Nv,dNv]=quadBasis(vl);
        for bv=0:2
            for au=0:2
                hij=H(pu+au,pv+bv);
                Z(ii,jj)=Z(ii,jj)+hij*Nu(au+1)*Nv(bv+1);
                dU(ii,jj)=dU(ii,jj)+hij*dNu(au+1)*Nv(bv+1);
                dV(ii,jj)=dV(ii,jj)+hij*Nu(au+1)*dNv(bv+1);
            end
        end
    end
end
end

function Afair = paperFairingEnergy(nPu,nPv,nCu,nCv)
% 论文式(19)--(20)：精确积分二次 B 样条的 huu^2+2huv^2+hvv^2。
% 3 点 Gauss--Legendre 对相关的最高 4 次多项式为精确积分。
nC=nCu*nCv; Afair=sparse(nC,nC);
g=[-sqrt(3/5),0,sqrt(3/5)]; gw=[5/9,8/9,5/9];
for pv=1:nPv
    for pu=1:nPu
        for iv=1:3
            v=1+g(iv); [Nv,dNv,ddNv]=quadBasis2(v);
            for iu=1:3
                u=1+g(iu); [Nu,dNu,ddNu]=quadBasis2(u);
                buu=zeros(1,nC); buv=buu; bvv=buu;
                for bv=0:2
                    for au=0:2
                        id=sub2ind([nCu,nCv],pu+au,pv+bv);
                        buu(id)=ddNu(au+1)*Nv(bv+1);
                        buv(id)=dNu(au+1)*dNv(bv+1);
                        bvv(id)=Nu(au+1)*ddNv(bv+1);
                    end
                end
                w=gw(iu)*gw(iv);
                Afair=Afair+w*(buu.'*buu+2*buv.'*buv+bvv.'*bvv);
            end
        end
    end
end
end

function [N,dN,ddN] = quadBasis2(t)
N=[1/2-t/2+t^2/8,1/2+t/2-t^2/4,t^2/8];
dN=[-1/2+t/4,1/2-t/2,t/4];
ddN=[1/4,-1/2,1/4];
end

function [N,dN] = quadBasis(t)
[N,dN,~] = quadBasis2(t);
end
