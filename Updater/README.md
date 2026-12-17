# FOSD 独立更新组件

该组件适用于 Windows x64 已部署程序，可从 GitHub Releases、当前主机或同网段更新源拉取版本清单和 ZIP，并在程序正常退出后覆盖安装。程序内检查和更新器使用相同的 GitHub 重定向白名单及 SHA-256 校验。

## 打包发行 ZIP

先准备好包含主 EXE、Release 版 Qt/VTK DLL、`platforms/qwindows.dll`、`sqldrivers/qsqlite.dll` 和 `config/core-defaults.ini` 的完整部署目录。脚本不构建程序或搜集 Qt/VTK 依赖，只负责从此目录筛选并压缩发行文件：

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\Updater\Pack-Release.ps1 `
  -SourceDir '.\path\to\deployed\FOSD' `
  -Version '3.0.1' `
  -Label 'FOSD_IMU'
```

默认输出到 `Release`，生成带时间戳的单根目录 ZIP 和同名 `.zip.sha256`。包内还会包含 `BUILD-INFO.json` 与逐文件 `SHA256SUMS.txt`；可将生成的 ZIP 交给 `Publish-Update.ps1` 发布。

脚本保留 `config/core-defaults.ini` 和 `data/QSS` 中的 QSS/许可证，排除本机 `config/parameters.ini`、其他运行配置、`data` 下模型/标定/采集内容、测试 EXE、日志和调试文件，并报告排除文件数量。它会验证必需的 Qt/VTK 运行依赖、ZIP 路径与压缩后文件哈希。若本机部署目录包含工程数据，打包前仍需人工审阅最终 ZIP。

## 发布新版本

发布主机须安装 Windows PowerShell 5.1 或 PowerShell 7，且与目标端能访问同一更新源。运行：

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\Updater\Publish-Update.ps1 `
  -PackagePath '.\Release\FOSD-Classic-QWidgets-3.0.0-win64-20261215-FOSD_IMU.zip' `
  -Version '3.0.1'
```

发布脚本会检查 ZIP 的路径安全性和主程序是否存在；按 ZIP SHA-256 保存不可变包，并原子更新 `Updater\Repository\manifest.json`。可用 `-ReleaseNotes '修复采集稳定性并改进三维显示'` 写入客户端可见的更新说明。SHA-256 在此用于下载完整性校验，并不代替发布者数字签名。

## 发布到 GitHub Releases

客户端默认检查 `https://github.com/Swimers/FOSD/releases/latest/download/manifest.json`。GitHub 上每个版本使用 `v版本号` 标签，Release 附件固定包含 `manifest.json`、标准命名的程序 ZIP 和 `.sha256` 文件。客户端只接受清单和安装包属于同一 GitHub 仓库的 Release 路径；下载过程最多跟随 5 次 HTTPS 跳转，只允许 GitHub 页面和 GitHub Release 附件域名。

先构建并打包目标版本，确保 EXE 内的版本号与 Release 版本一致。然后在已推送到 GitHub 的版本提交上建立并推送标签，登录 GitHub CLI：

```powershell
git tag v3.0.2
git push origin v3.0.2
gh auth login
```

发布脚本会计算 SHA-256、生成清单并上传附件。默认创建草稿，检查附件后再到 GitHub 发布页面正式发布：

```powershell
$package = Get-ChildItem '.\Release\FOSD-Classic-QWidgets-3.0.2-win64-*.zip' -File |
  Sort-Object LastWriteTime -Descending |
  Select-Object -First 1
if (-not $package) { throw '未找到 3.0.2 的发行 ZIP。' }
.\Updater\Publish-GitHubRelease.ps1 `
  -PackagePath $package.FullName `
  -Version '3.0.2' `
  -ReleaseNotes '修复已知问题并改进更新流程'
```

只有确认要立即发布为正式 Release 时才添加 `-Publish`。正式版发布后，`latest/download/manifest.json` 会指向最新的正式版本；预发布版本不会作为稳定更新源。已存在的 Git 标签或 Release 不会被覆盖，修正时应使用新版本号。GitHub CLI 只用于发布端，客户端匿名下载不需要 Token。

首次切换 GitHub 更新源需要安装包含本次 GitHub 下载兼容逻辑的版本。较早版本拒绝重定向，因此无法仅通过更改设置直接从 GitHub 下载。

## 提供更新

在发布主机启动只读文件服务：

```powershell
Set-ExecutionPolicy -Scope Process Bypass
.\Updater\Serve-Updates.ps1 -Prefix 'http://+:8765/'
```

服务只允许读取 `manifest.json` 和 SHA-256 命名的 ZIP，不会暴露更新脚本、日志、工程数据或工作区其他文件。监听所有网卡的 HTTP 可能需要管理员注册 URL ACL 并配置防火墙入站 TCP 8765。

该轻量服务没有账号认证或 TLS。HTTP 仅供可信隔离局域网临时使用；跨网段/公网应把它放在已配置 TLS 和身份认证的反向代理后，或只通过 VPN 暴露。生产部署还应签名版本清单并在客户端验证签名。

## 在目标电脑安装

将 `Updater` 目录复制到程序安装目录之外，例如 `C:\FOSD-Updater`。目标目录必须已有 `FOSD-Classic-QWidgets.exe`，并对当前操作账户可写；安装到受系统保护的目录时要提升运行权限。在目标电脑运行：

```powershell
Set-ExecutionPolicy -Scope Process Bypass
& 'C:\FOSD-Updater\UpdateClient.ps1' `
  -ManifestUrl 'http://发布主机IP:8765/manifest.json' `
  -InstallDir 'C:\FOSD' `
  -AllowInsecureHttp
```

默认只允许 HTTPS。仅可信隔离局域网才添加 `-AllowInsecureHttp`。`-CheckOnly` 会下载校验并报告将覆盖的文件，不执行替换。成功安装后可用 `-StartAfterUpdate` 启动新版本。

目标程序若未响应正常关闭，更新将中止；先在程序里保存数据后关闭，再重试。`-ForceStop` 会丢弃未保存状态，应谨慎使用。更新器默认只停止安装目录中同一路径的程序实例，不会关闭其他位置的同名程序。

## 数据、回滚和恢复

- 客户端拒绝局域网更新源的跨源包和重定向；GitHub 更新只允许同仓库 Release 附件及受限的 HTTPS 官方附件跳转。客户端还拒绝 HTTPS 降级、未知跳转主机、错误的 SHA-256、绝对路径、ZIP 路径穿越、链接、重名 Windows 路径、过大的包及安装目录重解析点。
- 更新前会在安装目录旁的 `<安装目录>.updater` 保存备份与恢复记录，再逐文件覆盖并核对安装后的哈希。更新中断后，先关闭程序再执行 `UpdateClient.ps1 -InstallDir 'C:\FOSD' -Recover`。
- 成功后保留原文件备份和 `installed.json`；更新所需 ZIP 和解压缓存会清理。失败但回滚完整时，恢复旧文件并清除挂起记录；回滚失败时保留备份和 `pending.json`，需人工排除文件锁后执行 `-Recover`。
- FOSD 的本地 `config/parameters.ini` 和 `data` 不会被包覆盖；包内的 `config/core-defaults.ini` 等程序文件可正常更新。更新不会删除新包中不存在的旧文件。

## 验证

用 Windows PowerShell 5.1 运行完整的本地 HTTP 端到端和安全回归测试（使用独立临时夹具，不修改真实安装）：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Updater\tests\Run-Tests.ps1
```

测试覆盖发布、远端下载、预检、覆盖/重启、配置和数据保留、错误哈希、跨源清单、ZIP 路径攻击、重解析点、并行运行锁、占用文件导致的自动回滚以及中断恢复。
