# FOSD 上位机更新操作

本文说明 Windows 发行包的构建与打包、GitHub Releases 发布，以及用户在上位机内检查和安装更新的操作。当前在线更新仓库为 `Swimers/FOSD-ReArc`，客户端默认清单地址为：

```text
https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json
```

仓库及正式 Release 附件需要公开，客户端匿名下载不需要 GitHub Token。发布人员需要对该仓库有写权限，并在发布电脑安装 GitHub CLI（`gh`）。

## 发布新版本

### 1. 配置版本并构建 Release

先确定一个尚未使用的三段版本号，例如 `3.0.3`。同一版本号必须用于程序、ZIP 和 GitHub 标签。仅给打包脚本传 `-Version` 不会改变程序显示的版本。

在项目根目录配置并构建目标程序。请使用与 Qt 安装包相匹配的 Visual Studio/MSVC 工具链和现有 CMake 预设或构建目录：

```powershell
$version = '3.0.3'

cmake -S . -B .\build\fosd-widgets `
  -DFOSD_CLASSIC_VERSION=$version

cmake --build .\build\fosd-widgets `
  --config Release `
  --target FOSD-Classic-QWidgets
```

打包前需要有完整的 Windows x64 Release 部署目录，目录根部包含 `FOSD-Classic-QWidgets.exe`，并包含脚本要求的 Qt、VTK 运行库和插件。常用目录为 `build/fosd-widgets/bin/Release`。如果构建产物尚未部署 Qt/VTK 依赖，请先用项目已有的部署流程完成部署。打包脚本只筛选和压缩部署文件，不会编译程序或收集运行库。

### 2. 生成发行 ZIP

在项目根目录运行：

```powershell
Set-ExecutionPolicy -Scope Process Bypass
$version = '3.0.3'

.\Updater\Pack-Release.ps1 `
  -SourceDir '.\build\fosd-widgets\bin\Release' `
  -Version $version `
  -Label 'FOSD_IMU'
```

`-SourceDir` 必须指向部署目录，而不是源码仓库根目录。可按实际情况替换为其他部署路径。脚本默认把结果写入项目根目录的 `Release` 文件夹，生成带时间戳的 ZIP 和 `.zip.sha256`，并在 ZIP 内生成 `BUILD-INFO.json`、`SHA256SUMS.txt` 和 `Updater` 子目录所需的客户端脚本。

打包会排除本机 `config/parameters.ini`、其他运行配置、`data` 下的模型/标定/采集文件、日志、测试程序和调试文件。它保留 `config/core-defaults.ini` 和 QSS 主题文件。检查脚本输出的排除数量，并抽查最终 ZIP 内容，确认其中没有本机数据或敏感文件。

版本与文件名示例：

```text
Release/FOSD-Classic-QWidgets-3.0.3-win64-FOSD_IMU-20261217-153000.zip
Release/FOSD-Classic-QWidgets-3.0.3-win64-FOSD_IMU-20261217-153000.zip.sha256
```

实际文件名的时间戳由脚本生成。传给发布脚本时使用刚生成的完整 ZIP 路径。

### 3. 将发布提交和版本标签推送到目标仓库

确保要发布的源代码提交已推送到 `Swimers/FOSD-ReArc`，然后在该提交上创建版本标签并推送。以下示例假设目标版本为 `3.0.3`，标签必须唯一：

```powershell
git status
git tag v3.0.3
git push https://github.com/Swimers/FOSD-ReArc.git HEAD
git push https://github.com/Swimers/FOSD-ReArc.git v3.0.3
```

如果目标仓库的默认分支或认证方式不同，按仓库配置调整推送命令。不要只把标签推送到其他仓库。发布脚本会检查标签是否已经存在于目标仓库，并且不会覆盖已存在的标签或 Release。

在 GitHub CLI 登录有仓库写权限的账号：

```powershell
gh auth login
gh auth status
```

### 4. 创建并检查 GitHub Release 草稿

从打包脚本输出中复制本次 ZIP 的实际完整路径，填写发布说明并运行：

```powershell
$package = '.\Release\FOSD-Classic-QWidgets-3.0.3-win64-FOSD_IMU-实际时间戳.zip'

.\Updater\Publish-GitHubRelease.ps1 `
  -PackagePath $package `
  -Version '3.0.3' `
  -ReleaseNotes '修复已知问题并改进更新流程'
```

脚本默认使用 `v` 加版本号作为标签；如果仓库约定使用其他标签格式，可通过 `-Tag` 显式指定，例如 `-Tag 'V3.5.2'`。标签必须与要发布的提交已推送到同一 GitHub 仓库。

脚本默认创建草稿 Release，上传 `manifest.json`、标准命名安装包 `FOSD-Classic-QWidgets-3.0.3-win64.zip` 和对应的 `.sha256`。它会校验 ZIP、生成 SHA-256 清单，并通过 GitHub CLI 下载回传附件进行哈希与清单核对。成功后会输出草稿地址、清单地址、包地址和哈希。

在输出的 GitHub 草稿页面检查标题、版本、说明和三个附件。确认正确后，在 GitHub 页面点击 **Publish release**。只有准备立即公开发布时，才在脚本命令末尾加 `-Publish`。使用 `-Prerelease` 创建预发布版本。预发布版本不会成为稳定版的 `latest` 更新源。

正式发布后，固定清单地址会提供最新正式版本。已发布版本不要替换附件；发现错误时递增版本号并重新发布。

### 5. 上线前验证

在干净的测试安装目录安装旧版本，确认应用显示的版本低于新版本。通过上位机启动检查或设置窗口手动检查，确认新版本号和 Release Notes 显示正确；点击更新，等待更新程序下载、校验、覆盖并重新启动应用。检查应用版本号已更新，且本地 `config/parameters.ini` 和 `data` 文件仍在。

发布端还可检查 Release 附件和清单：

```powershell
gh release view v3.0.3 --repo Swimers/FOSD-ReArc
Invoke-WebRequest `
  -Uri 'https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json' `
  -OutFile "$env:TEMP\fosd-manifest.json"
Get-Content "$env:TEMP\fosd-manifest.json" -Raw
```

首次真实 GitHub Release 的匿名下载及公网客户端更新，需要在 Release 正式发布后验证。仅有本地测试或草稿 Release 不能证明 `releases/latest` 已可供客户端使用。

## 上位机更新设置

主界面左下角的设置按钮打开“软件设置”窗口。进入左侧的“更新”页面可设置以下项目：

| 设置项 | 操作说明 |
| --- | --- |
| 清单地址 | 默认是 `https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json`。切换到其他更新源时填写完整清单 URL。 |
| 连接超时 | 默认 8 秒，可设为 1–30 秒。超时后跳过启动检查并进入主界面。 |
| 启动软件时自动检查更新 | 默认启用。关闭后启动时不显示检查窗口，仍可从本页手动检查。 |
| 允许可信局域网使用 HTTP 更新源 | 默认关闭。仅在可信局域网测试 HTTP 更新服务时启用。GitHub Releases 使用 HTTPS，无需开启。 |

修改后点击“保存并关闭”以保存设置。点击“取消”会放弃尚未保存的修改。“立即检查”使用当前窗口中的设置检查更新。配置的 HTTP 地址只有在启用 HTTP 选项后才可访问。

## 启动检查与拉起更新

启动检查默认开启。启动程序时会先显示简洁更新窗口并检查清单，找到新版本后显示当前版本、可用版本和发行说明：

- 点击“忽略并启动”会关闭检查窗口并进入主界面，本次更新不会安装。
- 点击“立即更新”会启动独立 PowerShell 更新进程并退出当前上位机。更新器会重新读取清单，核对预期版本及 SHA-256，等待程序关闭后覆盖程序文件并启动新版本。
- 当前已是最新版本时显示最新状态。连接超时或检查失败会自动跳过启动检查并进入主界面。

也可以在主界面打开“设置”→“更新”→“立即检查”。发现新版本后点“立即更新”即可拉起相同的更新流程。更新器要求目标安装目录可写。若安装在受 Windows 保护的目录，需使用具有相应写入权限的账户运行程序。

GitHub Release 的下载通过 HTTPS，并校验清单中的 SHA-256。客户端只接受当前 GitHub 仓库 Release 路径和允许的 GitHub 附件重定向。SHA-256 用于确认下载内容与清单一致，不是发布者数字签名。

## 手动运行更新器

发行包中包含 `Updater/UpdateClient.ps1` 和 `Updater/Updater.Core.psm1`。应用内更新会自动把它们复制到应用数据目录并调用。手动执行时，先把发行包内的 `Updater` 文件夹复制到安装目录之外，例如 `C:\FOSD-Updater`，再关闭上位机并运行：

```powershell
Set-ExecutionPolicy -Scope Process Bypass

& 'C:\FOSD-Updater\UpdateClient.ps1' `
  -ManifestUrl 'https://github.com/Swimers/FOSD-ReArc/releases/latest/download/manifest.json' `
  -InstallDir 'C:\FOSD' `
  -Product 'FOSD-Classic-QWidgets' `
  -Executable 'FOSD-Classic-QWidgets.exe'
```

将示例中的 `C:\FOSD` 替换为实际安装目录。安装目录根部必须有 `FOSD-Classic-QWidgets.exe`。仅检查下载并预检包而不安装，可添加 `-CheckOnly`。更新成功后自动启动新版本可添加 `-StartAfterUpdate`。

更新器可用于可信局域网 HTTP 源，但必须明确传入 `-AllowInsecureHttp`，例如：

```powershell
& 'C:\FOSD-Updater\UpdateClient.ps1' `
  -ManifestUrl 'http://发布主机IP:8765/manifest.json' `
  -InstallDir 'C:\FOSD' `
  -AllowInsecureHttp
```

HTTP 不加密且没有身份认证，不应用于公网发布。GitHub 更新不需要此参数。

## 局域网发布源

本地或隔离网络仍可使用 `Publish-Update.ps1` 和只读文件服务。先将 ZIP 发布到本机更新仓库，再启动服务：

```powershell
Set-ExecutionPolicy -Scope Process Bypass

.\Updater\Publish-Update.ps1 `
  -PackagePath '.\Release\实际发行包.zip' `
  -Version '3.0.3' `
  -ReleaseNotes '修复已知问题'

.\Updater\Serve-Updates.ps1 -Prefix 'http://+:8765/'
```

目标客户端的清单地址填写 `http://发布主机IP:8765/manifest.json`，并在设置中启用“允许可信局域网使用 HTTP 更新源”。主机防火墙需要允许 TCP 8765，网络隔离策略也必须允许客户端访问发布主机。该服务只用于可信内网。

## 失败恢复与验证

更新会在安装目录旁创建 `<安装目录>.updater` 状态目录，保留备份和恢复记录。更新意外中断时，先关闭上位机，再运行：

```powershell
& 'C:\FOSD-Updater\UpdateClient.ps1' `
  -InstallDir 'C:\FOSD' `
  -Recover
```

更新不会覆盖本机 `config/parameters.ini` 和 `data` 内容。更新失败时会尝试自动回滚；若文件仍被占用，关闭相关程序后再执行恢复命令。更新器默认等待目标程序正常关闭。`-ForceStop` 可能丢失未保存数据，仅在确认可以强制退出时使用。

运行完整的本地更新组件回归测试：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Updater\tests\Run-Tests.ps1
```

测试在独立临时目录中运行，覆盖发行包筛选与校验、本地 HTTP 下载、预检和覆盖、配置与数据保留、哈希错误、恶意 ZIP 路径、并行锁、自动回滚和中断恢复。真实 GitHub 发布仍需在有仓库权限且能访问 GitHub 的环境完成发布后端到端验证。
