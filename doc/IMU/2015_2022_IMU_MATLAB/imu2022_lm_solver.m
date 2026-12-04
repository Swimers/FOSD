function [Q,logbook] = imu2022_lm_solver(Qstart,ref,nTarget,cfg)
% IMU2022_LM_SOLVER 完整写出LM算法每步、接受/拒绝、阻尼及停止诊断。
% 与2022论文Sec 5.2的Gauss-Newton/Levenberg-Marquardt思路对应；
% 由于2022测量约束已改为IMU法向，求解结果也属于适配版本。
q=Qstart(:);m=numel(q);
assert(m==ref.model.numUnknowns,'初始控制点数与约束模型不匹配');
mu=cfg.lmMuInitial;
accepted=0;rejected=0;history=nan(cfg.lmMaxIter,8);
status='达到最大迭代次数';
for it=1:cfg.lmMaxIter
    [r,J]=imu2022_residual_jacobian(q,ref,nTarget,cfg);
    cost=0.5*sum(r.^2);
    H=J.'*J;g=J.'*r;
    gradInf=norm(g,inf);
    sv=svd(J,'econ');
    if isempty(sv),scaledCond=Inf;
    else,scaledCond=sv(1)/max(sv(end),eps);end
    history(it,:)=[it,cost,gradInf,mu,NaN,0,NaN,scaledCond];
    if gradInf<=cfg.lmGradientTol
        status='一阶梯度满足阈值';break;
    end
    D=max(sum(J.^2,1)',1e-9);
    stepAccepted=false;
    for attempt=1:cfg.lmMaxReject
        % 正规方程加入按列尺度匹配的对角阻尼；欠定时仍有唯一数值步长。
        step=-(H+mu*diag(D))\g;
        if any(~isfinite(step))
            mu=10*mu;rejected=rejected+1;continue;
        end
        if norm(step)<cfg.lmStepTol*(1+norm(q))
            status='步长满足阈值';
            break;
        end
        qTry=q+step;
        [rTry,~,termsTry]=imu2022_residual_jacobian(qTry,ref,nTarget,cfg);
        trialCost=0.5*sum(rTry.^2);
        % 小变形时不允许片面倒转（使材料叉积方向颠倒）。
        Qtry=reshape(qTry,[],3);
        currentNormal=cross(ref.model.Bus*Qtry,ref.model.Bvs*Qtry,2);
        vol=sqrt(sum(currentNormal.^2,2));
        if any(vol<1e-10)
            allowable=false;
        else
            currentNormal=currentNormal./vol;
            allowable=all(sum(currentNormal.*nTarget,2)>0);
        end
        if trialCost<cost && allowable && isfinite(termsTry.weightedCost)
            q=qTry;
            accepted=accepted+1;
            stepAccepted=true;
            mu=max(mu/3,1e-12);
            history(it,5:7)=[norm(step),1,trialCost];
            if cost-trialCost<cfg.lmFtol*(1+cost)
                status='代价下降满足阈值';
            end
            break;
        else
            mu=mu*8;
            rejected=rejected+1;
            if mu>cfg.lmMuMaximum
                status='阻尼系数过大，可能发生病态或测量不一致';
                break;
            end
        end
    end
    if ~stepAccepted
        if strcmp(status,'步长满足阈值')||mu>cfg.lmMuMaximum
            break;
        end
        status='连续多次拒绝更新：局部极小值或数值不稳定';
        break;
    end
    if strcmp(status,'代价下降满足阈值'),break;end
end
history=history(1:it,:);
[r,J,terms]=imu2022_residual_jacobian(q,ref,nTarget,cfg);
Jcore=J(1:ref.model.nPhysicalEquations,:);
s=svd(Jcore,'econ');
if isempty(s)
    rankCore=0;condNonzero=Inf;
else
    threshold=max(size(Jcore))*eps(max(s));
    rankCore=sum(s>threshold);
    if rankCore>0,condNonzero=s(1)/s(rankCore);
    else,condNonzero=Inf;end
end
Q=reshape(q,[],3);
logbook=struct();
logbook.finalCost=0.5*sum(r.^2);
logbook.iterations=it;
logbook.status=status;
logbook.converged=~contains(status,'达到最大')&&...
  ~contains(status,'病态')&&~contains(status,'局部极小值');
logbook.acceptedSteps=accepted;
logbook.rejectedSteps=rejected;
logbook.history=history;
logbook.historyLabels={'iteration','cost','gradientInf','mu','stepNorm',...
  'accepted','trialCost','JacobianCondition'};
logbook.totalJacobianRank=rank(J);
logbook.coreJacobianRank=rankCore;
logbook.coreJacobianNullity=m-rankCore;
logbook.numUnknowns=m;
logbook.coreConditionNonzero=condNonzero;
logbook.coreSingularValues=s;
logbook.terms=terms;
% 未知数36个，核心方程秩未补足时，正则化先验会主导不可观测模态。
if logbook.coreJacobianNullity>4
    warning('核心约束在当前解处的雅可比零空间维数=%d（超过4个刚体规范）。解不唯一或非常不稳定。',...
        logbook.coreJacobianNullity);
end
if ~logbook.converged
    warning('2022 LM求解停止原因: %s；检查残差和奇异值。',status);
end
end
