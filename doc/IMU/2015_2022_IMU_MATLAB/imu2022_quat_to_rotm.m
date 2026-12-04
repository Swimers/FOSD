function R = imu2022_quat_to_rotm(q,convention)
% 四元数[w x y z]转旋转矩阵；同时核对用户旧程序的世界系约定。
if nargin<2,convention='bodyToWorld';end
q=q(:).'/norm(q);w=q(1);x=q(2);y=q(3);z=q(4);
R=[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w);...
   2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w);...
   2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)];
if strcmpi(convention,'worldToBody'),R=R.';
elseif ~strcmpi(convention,'bodyToWorld')
    error('未知四元数旋转约定: %s',convention);
end
end
