function data = imu2022_read_csv(csvFile,cfg)
% IMU2022_READ_CSV
% 逐行解析原始采集CSV，不依赖readtable猜测类型，避免尾随逗号产生第32列。
% 原始第2列是设备名，如COM12_9600_50或COM1250；第28:31列为四元数。
% 每个CSV被看作静止在某一形状的重复采样，不负责动态逐帧重构。
if ~isfile(csvFile), error('CSV文件不存在: %s',csvFile); end
fid = fopen(csvFile,'r','n','UTF-8');
if fid<0, error('无法打开CSV: %s',csvFile); end
fileCloser=onCleanup(@()fclose(fid)); %#ok<NASGU>
fgetl(fid); % 略过包含BOM的表头；后续按固定列号读取
ids = cfg.sensorIDs(:);
N=numel(ids); qRows=cell(N,1); timeRows=cell(N,1);
for i=1:N, qRows{i}=zeros(0,4);timeRows{i}={};end
nRows=0; nBad=0; nUnknown=0;
while true
    tline=fgetl(fid);
    if ~ischar(tline),break;end
    if isempty(strtrim(tline)),continue;end
    nRows=nRows+1;
    fields=strsplit(tline,',','CollapseDelimiters',false);
    if numel(fields)<max(cfg.quatCols), nBad=nBad+1;continue;end
    found=regexp(strtrim(fields{2}),'(\d{2})\s*$','tokens','once');
    if isempty(found),nBad=nBad+1;continue;end
    which=find(ids==str2double(found{1}),1);
    if isempty(which),nUnknown=nUnknown+1;continue;end
    q=str2double(strtrim(fields(cfg.quatCols)));
    if any(~isfinite(q))||numel(q)~=4||norm(q)<1e-8
        nBad=nBad+1;continue;
    end
    if strcmpi(cfg.quatOrder,'xyzw'),q=q([4 1 2 3]);end
    q=q(:).'/norm(q);
    qRows{which}(end+1,:)=q; %#ok<AGROW>
    timeRows{which}{end+1}=strtrim(fields{1}); %#ok<AGROW>
end
qMeans=zeros(N,4);nWorld=zeros(N,3); stats=zeros(N,5);
for i=1:N
    q=qRows{i}; n=size(q,1);
    if n<cfg.minSamplesPerImu
        error('CSV %s 设备%d有效条数=%d，小于阈值%d',csvFile,ids(i),n,cfg.minSamplesPerImu);
    end
    % Markley法：q与-q等价，无须人工逐条统一符号。
    qm = localMarkley(q);
    delta=2*acosd(min(1,abs(q*qm.')));
    keep=delta<=cfg.outlierAngle_deg;
    if sum(keep)>=cfg.minSamplesPerImu && any(~keep)
        qm=localMarkley(q(keep,:));
        delta=2*acosd(min(1,abs(q(keep,:)*qm.')));
    else
        keep=true(size(delta));
    end
    qMeans(i,:)=qm;
    R=imu2022_quat_to_rotm(qm,cfg.quatConvention);
    nWorld(i,:)=(R*[0;0;1]).';
    stats(i,:)=[ids(i),n,sum(keep),std(delta),max(delta)];
    if stats(i,4)>cfg.warnAngleStd_deg
        warning('设备%d的姿态角离散程度 %.2f 度：可能不属于稳定静态窗口。',ids(i),stats(i,4));
    end
end
if nBad>0,warning('%s 中有%d行数据解析失败。',csvFile,nBad);end
if nUnknown>0,warning('%s 中有%d行不是8个目标设备。',csvFile,nUnknown);end
data=struct();
data.csv=csvFile;
data.ids=ids;
data.quaternionWXYZ=qMeans;
data.normalWorld=nWorld;
data.stats=stats;
data.statsColumns={'id','rawCount','usedCount','angularStd_deg','maxDeviation_deg'};
data.rowCount=nRows;
data.badRowCount=nBad;
data.timeStrings=timeRows;
data.description='一个CSV对应静态形状重复测量的8路IMU平均姿态';
end

function qm = localMarkley(q)
q=q./sqrt(sum(q.^2,2));
[V,D]=eig(q.'*q);
[~,idx]=max(real(diag(D)));
qm=real(V(:,idx)).';
qm=qm/norm(qm);
if qm(1)<0,qm=-qm;end
end
