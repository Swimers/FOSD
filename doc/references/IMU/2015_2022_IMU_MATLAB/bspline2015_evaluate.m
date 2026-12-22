function [Z,Zx,Zy,B,Dx,Dy,Dxx,Dxy,Dyy] = bspline2015_evaluate(model,u_cm,v_cm)
% BSPLINE2015_EVALUATE 2015均匀双二次B样条的高度、导数与线性设计矩阵。
% 对所有给定坐标严格使用论文基函数N0,N1,N2及一阶二阶导数；
% 对应像素中心在每个20cm间距的半整数位置。
% 模型使用全局共享控制网，patch之间自动具有C1连续性。
if numel(u_cm)~=numel(v_cm),error('u/v点数不一致');end
sz=size(u_cm);u=u_cm(:);v=v_cm(:);n=numel(u);
nCu=model.nControlU;nCv=model.nControlV;nc=nCu*nCv;
B=zeros(n,nc);Dx=B;Dy=B;Dxx=B;Dxy=B;Dyy=B;
u0=model.domainXY(1,1);v0=model.domainXY(2,1);
du=model.dx;dv=model.dy;
for k=1:n
    us=(u(k)-u0)/du;vs=(v(k)-v0)/dv;
    if us< -1e-9 || us>model.M+1e-9 || vs< -1e-9 || vs>model.N+1e-9
        error('2015重构区域外不能评价：u=%.4g,v=%.4g cm',u(k),v(k));
    end
    pu=min(model.M/2-1,max(0,floor(min(us,model.M-1e-10)/2)));
    pv=min(model.N/2-1,max(0,floor(min(vs,model.N-1e-10)/2)));
    tu=us-2*pu;tv=vs-2*pv;
    [a,da,dda]=localBasis(tu);
    [b,db,ddb]=localBasis(tv);
    for j=1:3
        for i=1:3
            c=sub2ind([nCu nCv],pu+i,pv+j);
            B(k,c)=a(i)*b(j);
            Dx(k,c)=da(i)*b(j)/du;
            Dy(k,c)=a(i)*db(j)/dv;
            Dxx(k,c)=dda(i)*b(j)/du^2;
            Dxy(k,c)=da(i)*db(j)/(du*dv);
            Dyy(k,c)=a(i)*ddb(j)/dv^2;
        end
    end
end
if isfield(model,'h') && ~isempty(model.h)
    Z=reshape(B*model.h,sz);
    Zx=reshape(Dx*model.h,sz);
    Zy=reshape(Dy*model.h,sz);
else
    Z=[];Zx=[];Zy=[];
end
end
function [N,dN,ddN]=localBasis(t)
% Yamaura et al. 2015, Eq.(4),(12), 0<=t<=2.
N=[0.5-t/2+t^2/8,0.5+t/2-t^2/4,t^2/8];
dN=[-0.5+t/4,0.5-t/2,t/4];
ddN=[0.25,-0.5,0.25];
end
