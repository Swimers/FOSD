function [B,Bu,Bv,Buu,Buv,Bvv] = imu2022_lagrange_matrix(u,v,ref)
% IMU2022_LAGRANGE_MATRIX  双变量Lagrange插值多项式及一/二阶解析导数。
%
% r(u,v)=sum_{i=1}^{Nu}sum_{j=1}^{Nv}Q_{ij} L_i(u)L_j(v)
% 向量化后： r=B*Q, r_u=Bu*Q, r_v=Bv*Q.
% 控制点按MATLAB列优先顺序排列(i沿u最快，j沿v次之)，即
% Q(:,:) = [ reshape(X,[],1), reshape(Y,[],1), reshape(Z,[],1) ]。
%
% 不依赖Curve Fitting/Optimization/Symbolic Toolbox。
assert(numel(u)==numel(v),'u,v查询点必须等长');
u=u(:);v=v(:);N=numel(u);
nu=numel(ref.nodesU);nv=numel(ref.nodesV);
B=zeros(N,nu*nv);Bu=B;Bv=B;Buu=B;Buv=B;Bvv=B;
for k=1:N
    [Lu,dLu,ddLu]=localOneDim(u(k),ref.nodesU);
    [Lv,dLv,ddLv]=localOneDim(v(k),ref.nodesV);
    B(k,:)=kron(Lv,Lu);
    Bu(k,:)=kron(Lv,dLu);
    Bv(k,:)=kron(dLv,Lu);
    Buu(k,:)=kron(Lv,ddLu);
    Buv(k,:)=kron(dLv,dLu);
    Bvv(k,:)=kron(ddLv,Lu);
end
end

function [L,dL,ddL] = localOneDim(x,nodes)
% 使用乘积形式的精确解析多项式导数，节点处不会出现0/0。
% 为了降低厘米尺度下的数值病态，先将节点规范化到[-1,1]。
nodes=nodes(:).';
mid=(min(nodes)+max(nodes))/2;
half=(max(nodes)-min(nodes))/2;
assert(half>0 && numel(unique(nodes))==numel(nodes),'Lagrange节点必须互异');
y=(x-mid)/half;yNodes=(nodes-mid)/half;
n=numel(nodes);L=zeros(1,n);dL=L;ddL=L;
for i=1:n
    idx=[1:i-1,i+1:n];
    others=yNodes(idx);
    denom=prod(yNodes(i)-others);
    L(i)=prod(y-others)/denom;
    acc1=0;acc2=0;
    for j=1:numel(others)
        rest=others([1:j-1,j+1:end]);
        acc1=acc1+prod(y-rest)/denom;
        for k=1:numel(rest)
            last=rest([1:k-1,k+1:end]);
            acc2=acc2+prod(y-last)/denom;
        end
    end
    dL(i)=acc1/half;
    ddL(i)=acc2/(half^2);
end
end
