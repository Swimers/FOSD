function [residual,J,predicted] = imu2022_original_angle_constraints(Q,ref,sensorUV,measuredTanAngles,sourceXYZ_cm)
% IMU2022_ORIGINAL_ANGLE_CONSTRAINTS
% 2022 Talon & Pellegrino 论文 Sec.4 Eq.(24),(25) 的【原始光学测角模型】。
% 此模块用于明确呈现/验证原论文与IMU替代测量模型的数学差别：
%   tan(alpha) = (r·r_v)/(r·n) * |n|/|r_v|
%   tan(beta)  = (r·r_u)/(r·n) * |n|/|r_u|
% 其中r=空间曲面点-光源坐标（光源在论文中取为坐标原点），
%   n=r_u×r_v（不要求单位化）。
%
% 输入:
%   Q: Nu*Nv x 3 当前空间控制点（厘米）
%   ref: 含Lagrange节点位置的参考结构
%   sensorUV: Ns x 2 材料坐标（厘米）
%   measuredTanAngles: Ns x 2 外部光学角传感器真正测得的tan(alpha),tan(beta)
%   sourceXYZ_cm: 1 x 3光源在世界系中的已测位置
%
% 输出:
%   residual: [predictedAlphaTan - measuredAlphaTan;
%              predictedBetaTan - measuredBetaTan]
%   J: 2Ns x (3*Nc) 全部解析雅可比，可由本文件验证
%   predicted: Ns x 2 模型预测的tan(alpha),tan(beta)
%
% 重要：用户data_0/data_1 CSV只有IMU四元数，没有“光源->传感器”
% 的射线角度观测，故该模块【不会】在IMU版主程序中被假造测量值调用。
% 不能把IMU法向与原论文光学α,β混为一谈。
if nargin<5||isempty(sourceXYZ_cm),sourceXYZ_cm=[0 0 0];end
assert(size(Q,2)==3,'Q应为N×3');
assert(size(sensorUV,2)==2,'sensorUV应为Ns×2');
ns=size(sensorUV,1);nc=size(Q,1);
assert(isequal(size(measuredTanAngles),[ns 2]),'输入角度应为Ns×2');
assert(numel(sourceXYZ_cm)==3,'光源坐标必须是1×3');
[B,Bu,Bv]=imu2022_lagrange_matrix(sensorUV(:,1),sensorUV(:,2),ref);
X=bsxfun(@minus,B*Q,sourceXYZ_cm(:).');
U=Bu*Q;V=Bv*Q;
N=cross(U,V,2);
numN=sqrt(sum(N.^2,2));numU=sqrt(sum(U.^2,2));numV=sqrt(sum(V.^2,2));
dotRN=sum(X.*N,2);
if any(numN<1e-10)||any(numU<1e-10)||any(numV<1e-10)||any(abs(dotRN)<1e-8)
    error(['光学角度约束发生奇点：局部切向退化或r·n接近零。',...
           '需要改变光源位置或排除该测量点。']);
end
numAlpha=sum(X.*V,2);
numBeta=sum(X.*U,2);
Falpha=numAlpha.*numN./(dotRN.*numV);
Fbeta=numBeta.*numN./(dotRN.*numU);
predicted=[Falpha,Fbeta];
residual=[Falpha-measuredTanAngles(:,1);Fbeta-measuredTanAngles(:,2)];
if nargout<2,J=[];return;end
J=zeros(2*ns,3*nc);
for s=1:ns
    r=X(s,:);u=U(s,:);v=V(s,:);n=N(s,:);
    a=numAlpha(s);b=numBeta(s);den=dotRN(s);
    nLen=numN(s);uLen=numU(s);vLen=numV(s);
    for k=1:nc
        for c=1:3
            idx=(c-1)*nc+k;
            % 几何曲面位置/一阶导数/交叉法向的线性扰动
            dr=zeros(1,3);du=dr;dv=dr;
            dr(c)=B(s,k);
            du(c)=Bu(s,k);
            dv(c)=Bv(s,k);
            dn=cross(du,v)+cross(u,dv);
            dAlphaNumer=dot(dr,v)+dot(r,dv);
            dBetaNumer =dot(dr,u)+dot(r,du);
            dDen        =dot(dr,n)+dot(r,dn);
            dNLen       =dot(n,dn)/nLen;
            dULen       =dot(u,du)/uLen;
            dVLen       =dot(v,dv)/vLen;
            % d[(r·t)|n|/((r·n)|t|)]的解析链式求导；
            % 绝不除以(r·t)，因此零倾角时同样保持数值稳定。
            J(s,idx)=(nLen/(den*vLen))*dAlphaNumer+...
                 (a/(den*vLen))*dNLen-...
                 (a*nLen/(den*den*vLen))*dDen-...
                 (a*nLen/(den*vLen*vLen))*dVLen;
            J(ns+s,idx)=(nLen/(den*uLen))*dBetaNumer+...
                 (b/(den*uLen))*dNLen-...
                 (b*nLen/(den*den*uLen))*dDen-...
                 (b*nLen/(den*uLen*uLen))*dULen;
        end
    end
end
end
