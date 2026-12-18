# FOSD Windows 构建、发布与更新

上位机从公开仓库 [Swimers/FOSD](https://github.com/Swimers/FOSD) 的 GitHub Releases 检查并下载更新。默认清单：

`https://github.com/Swimers/FOSD/releases/latest/download/manifest.json`

客户机无需登录 GitHub。以下命令从仓库根目录在 PowerShell 中运行；自动化发布见 [Agent 发布流程](RELEASE-AGENT.md)。

## 1. 确定版本并手动构建

选择尚未发布的三段版本号，将根目录 [CMakeLists.txt](../CMakeLists.txt) 中的 `FOSD_CLASSIC_VERSION` 改为该版本。打包参数只控制包名和元数据，应用版本在编译时写入。正式版统一使用大写 `V` 标签，如 `V4.0.0`；实际操作前核对该标签和 Release 是否已存在。

使用 Windows x64、Visual Studio 2017（含 v141 x64 和 Windows SDK）、CMake（例如已验证的 3.31.12）、Qt 5.12.2 `msvc2017_64`、与 Qt/MSVC 匹配的 VTK 8.2。仓库 VTK SDK 主要提供头文件和链接库；另需完整的 VTK Release 运行 DLL。建议从 **x64 Native Tools Command Prompt for VS 2017** 启动 `powershell -NoLogo`。若系统有多套 CMake，下面的 `cmake` 可替换为已校验的完整路径。

~~~powershell
$version = '4.0.0' # 示例，按本次发布修改
$tag = "V$version"
$repo = 'Swimers/FOSD'
$qtRoot = 'D:/AppData/Qt/Qt5.12.2/5.12.2/msvc2017_64'
$vtkRoot = (Resolve-Path '.\lib\VTK\VTK-Win-release').Path
$vtkBin = 'D:/VTK/VTK-complete/bin' # 改为本机匹配的 VTK DLL 目录
$build = Join-Path (Get-Location) "build\release-$version"
$deploy = Join-Path $build 'deploy\Release'

cmake --preset fosd-widgets -B $build `
  "-DFOSD_CLASSIC_VERSION=$version" "-DFOSD_QT_ROOT=$qtRoot" `
  "-DFOSD_VTK_TYPES_INCLUDE_DIR=$vtkRoot/include/vtk-8.2" `
  "-DFOSD_VISUALIZATION_VTK_ROOT=$vtkRoot" "-DFOSD_VISUALIZATION_VTK_RUNTIME_DIR=$vtkBin"
cmake --build $build --config Release --target FOSD-Classic-QWidgets test_update_features --parallel

$previousPath = $env:PATH
$previousPluginPath = $env:QT_QPA_PLATFORM_PLUGIN_PATH
$env:PATH = "$qtRoot/bin;$vtkBin;$previousPath"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "$qtRoot/plugins/platforms"
ctest --test-dir $build -C Release -R '^test_update_features$' --output-on-failure
$env:PATH = $previousPath
$env:QT_QPA_PLATFORM_PLUGIN_PATH = $previousPluginPath
~~~

任一命令失败先处理再继续。CMake 会在 `deploy/Release` 生成可直接运行的部署目录，运行 `windeployqt` 并部署 VTK、应用运行库、配置和更新脚本。可执行测试仍在 `bin/Release`，不要用该目录打包。完整构建选项见[构建说明](../doc/build-presets.md)。

~~~text
deploy/Release/                 # ZIP 解压后的同一布局
├── FOSD-Classic-QWidgets.exe   # 启动入口
├── qt.conf
├── lib/
│   ├── FOSD-Classic-Application.dll
│   ├── Qt5*.dll、vtk*.dll 等运行库
│   └── plugins/               # platforms/、sqldrivers/ 等 Qt 插件类别
├── config/
├── Updater/
└── data/                       # 发行 ZIP 中由打包脚本加入默认模型
~~~

无需设置 Qt / VTK 的 `PATH` 来启动部署目录中的程序。不要把 DLL 手动复制回根目录。若在干净机器上仍缺少 MSVC 运行库，安装 x64 Visual C++ Redistributable 后复测。

## 2. 打包并检查 ZIP

~~~powershell
Set-ExecutionPolicy -Scope Process Bypass
$package = .\Updater\Pack-Release.ps1 -SourceDir $deploy -Version $version -Label 'FOSD'
$package | Format-List
~~~

`-SourceDir` 指向本次构建的 `deploy/Release`。打包脚本会检查启动所需文件，把其他编译步骤生成的独立 DLL 归入 `lib/`，并保留 Qt 插件类别。如果两个文件映射到同一个位置，脚本会中止，避免打包时静默覆盖。脚本将 ZIP 和 SHA-256 校验文件写到 `Release/`，用 `$package.Archive` 取实际 ZIP。发布脚本校验包内 `BUILD-INFO.json` 的版本及产品信息；打包不会修改程序版本或把 ZIP 纳入 Git。

打包时从源码树的 `data/Model`（Windows 上 `data/model` 等价）读取两个默认 STL，放入包内对应目录：`LeftWing2_new.stl` 用于机翼算法，`imu_flat_reference_800x400mm.stl` 用于 IMU B 样条算法。可以用 `-ModelSourceDir` 指定这两个文件所在目录；任一缺失会中止打包。其他模型、采集数据、本机配置、日志和调试文件不打包；包内保留默认配置及部署目录已有的 QSS 资源。

发布前抽查 ZIP 路径和资源，确认只有这两个默认模型；在没有开发环境 PATH 的干净 Windows x64 目录解压启动，检查版本、界面和算法的默认模型绑定。不要复用上次打包的 ZIP。

## 3. 推送提交和标签

确认当前发布提交已包含版本变更以及两个默认模型，且工作区无未纳入本次构建的变更。检查 `origin` 指向 `https://github.com/Swimers/FOSD.git`，将要发布的提交按仓库流程合入并推送到 `main`；在该提交上创建标签。以下命令假设已切到正确的发布提交，且已先确认同名标签不存在：

~~~powershell
git status --short --branch
git remote -v
git fetch origin main --tags
git merge-base --is-ancestor HEAD origin/main
# 上一条退出码必须为 0；HEAD 必须与实际构建的提交一致。
git tag -a $tag -m "FOSD $version"
git push origin "refs/tags/$tag"
~~~

## 4. 发布到 GitHub Releases

两种方式任选其一。使用同一份说明作为 Release 正文及应用内更新说明（最多 8,000 字符）：

~~~powershell
$notes = "修复……；新增……" # 改为本次发行说明，可用 Get-Content -Raw -Encoding UTF8 读取文件
~~~

**使用 GitHub 网页手动上传**：生成三个待上传附件，无需 GitHub CLI 或联网。准备目录必须尚不存在：

~~~powershell
$prepared = .\Updater\Publish-GitHubRelease.ps1 -PackagePath $package.Archive `
  -Version $version -Tag $tag -GitHubRepository $repo -ReleaseNotes $notes `
  -PrepareDirectory ".\build\release-assets-$version"
$prepared | Format-List
~~~

到 [GitHub Releases](https://github.com/Swimers/FOSD/releases) 新建草稿，选择已推送的 `$tag`，将 `release-notes.md` 内容填到正文，上传 `manifest.json`、`FOSD-Classic-QWidgets-<版本>-win64.zip` 和对应的 `.zip.sha256`。不要改附件名或上传带时间戳的原名 ZIP；清单引用的是标准文件名。

**使用 GitHub CLI 上传**：确保 `gh` 在 PATH，且 `gh auth status` 显示已登录有写权限的账号：

~~~powershell
$draft = .\Updater\Publish-GitHubRelease.ps1 -PackagePath $package.Archive `
  -Version $version -Tag $tag -GitHubRepository $repo -ReleaseNotes $notes
$draft | Format-List
~~~

脚本默认创建草稿并下载三个附件回验。审阅草稿后，在 GitHub 页面发布并设为 **Latest**，或运行 `gh release edit $tag --repo $repo --draft=false --latest`。预发布版和只有说明的历史 Release 不应设为 Latest。正式版有问题时，递增版本号重新发布。

## 5. 验证公网更新

正式发布后，用匿名请求检查 `latest`，确认版本、说明和下载包哈希：

~~~powershell
$manifestUrl = 'https://github.com/Swimers/FOSD/releases/latest/download/manifest.json'
$manifest = Invoke-RestMethod -Uri $manifestUrl
if ($manifest.version -ne $version) { throw "Latest 指向了 $($manifest.version)" }
$manifest | Format-List version, releaseNotes, packageUrl, sha256
$download = Join-Path $env:TEMP ("FOSD-verify-" + [guid]::NewGuid() + '.zip')
Invoke-WebRequest -UseBasicParsing -Uri $manifest.packageUrl -OutFile $download
if ((Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ine $manifest.sha256) {
    throw 'Release ZIP SHA-256 不匹配'
}
~~~

再用可写目录中的旧版测试副本执行“立即检查”→“立即更新”。应显示新版号和说明，安装后自动重启；检查应用版本、`config/parameters.ini`、已有模型和本地数据。更新会补齐缺失的两个默认模型，同名已有模型保持原样。

较旧版本在线升级后，原目录里可能保留旧 DLL，因为更新器只覆盖包中的文件。新启动程序使用 `lib/` 下的依赖；如需无旧文件的安装目录，用新 ZIP 解压到空目录后迁移本机配置和数据。

## 用户如何检查和更新

启动时默认显示简洁的检查窗口。找到新版时可“立即更新”或“忽略并启动”；没有新版、检查失败或达到连接超时会进入主界面。左下角 **软件设置 → 更新** 可手动检查、启停启动检查、设置超时（默认 8 秒，可设 1–30 秒）。

清单地址留空保存会恢复默认。也可填写公开 GitHub Release 的指定标签清单，例如 `https://github.com/Swimers/FOSD/releases/download/V3.5.2/manifest.json`。新版首次运行时会把旧配置中不受支持的地址换成默认源；如果旧版无法通过原地址更新，可先在旧版中改为上述默认地址，或手动安装新版。安装包必须来自清单所在仓库的 Release；下载走 HTTPS 并核对 SHA-256。

需要手动运行时，将发行包的 `Updater` 文件夹复制到安装目录之外，关闭上位机：

~~~powershell
Set-ExecutionPolicy -Scope Process Bypass
& 'C:\FOSD-Updater\UpdateClient.ps1' `
  -ManifestUrl 'https://github.com/Swimers/FOSD/releases/latest/download/manifest.json' `
  -InstallDir 'C:\FOSD' -StartAfterUpdate
~~~

用实际路径替换示例。先预检可使用 `-CheckOnly`（下载和校验，不覆盖程序）。如果更新中断并提示存在未完成事务，执行 `& 'C:\FOSD-Updater\UpdateClient.ps1' -InstallDir 'C:\FOSD' -Recover`；备份和更新记录在安装目录旁的 `FOSD.updater` 中。维护者可用 `.\Updater\tests\Run-Tests.ps1` 离线验证打包、安装及回滚。
