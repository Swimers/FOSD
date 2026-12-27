# FOSD Windows 安装器打包说明（Inno Setup）

本目录基于 **Inno Setup 6** 为 `FOSD-Classic-QWidgets` 生成 Windows x64 单文件离线安装程序（`*-Setup.exe`）及其 `.sha256` 校验文件。

## 目录内容

- [FOSD-Classic-QWidgets.iss](FOSD-Classic-QWidgets.iss)：Inno Setup 6 安装脚本（UTF-8 with BOM）
- [Build-Installer.ps1](Build-Installer.ps1)：一键打包脚本，负责对接 [Pack-Release.ps1](../Updater/Pack-Release.ps1) 或已有发行 ZIP 并调用 `ISCC.exe`
- [languages/ChineseSimplified.isl](languages/ChineseSimplified.isl)：官方维护的简体中文语言包（配套英文默认语言）

## 安装器特性

- **用户级免提权安装**：`PrivilegesRequired=lowest`，默认安装至 `%LocalAppData%\Programs\FOSD`（支持自定义路径及中文/空格路径），无需 UAC 管理员权限，确保运行时写入 `config/parameters.ini` 与内置 [UpdateClient.ps1](../Updater/UpdateClient.ps1) 在线更新具备写权限。
- **与内置更新器协同**：
  - 安装器负责首次离线安装、覆盖升级与卸载；后续版本更新交由软件内置 `Updater` 完成。
  - 覆盖安装前会清理旧版 `lib/` 与 `Updater/`，避免残留旧版本 Qt/VTK DLL；默认模型（`data/Model/*`）采用 `onlyifdoesntexist`，不覆盖用户已修改的本地模型；不覆盖 `config/parameters.ini`。
  - 卸载时自动清理 `lib/`、`Updater/`、`docs/` 与旁侧 `<InstallDir>.updater` 事务目录，并弹窗询问是否同时删除用户配置（`config/parameters.ini`）与本地数据目录（`data/`）。
- **静默安装 / 卸载支持**：
  - 静默安装：`FOSD-Classic-QWidgets-<version>-win64-Setup.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART`
  - 静默卸载（保留用户配置与数据）：`unins000.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART`
  - 静默卸载并彻底清除用户配置与数据：附加 `/PURGEUSERDATA`
- **双语与压缩**：自动按系统语言切换简体中文 / 英文；采用 `lzma2/ultra64` 固实压缩。

## 前置依赖

1. Windows x64 与 PowerShell 5.1+（或 PowerShell 7）。
2. 已安装 **Inno Setup 6**（`Build-Installer.ps1` 会依次查找 `-IsccPath`、环境变量 `INNO_SETUP_ISCC`、`PATH`、`D:\AppData\InnoSetup\ISCC.exe` 以及标准安装目录）。

## 使用方式

### 方式一：基于已有发行 ZIP 打包（推荐）

直接使用 [Pack-Release.ps1](../Updater/Pack-Release.ps1) 生成的发行 ZIP（版本号会自动从包内 `config/BUILD-INFO.json` 读取，也可通过 `-Version` 显式指定）：

```powershell
Set-ExecutionPolicy -Scope Process Bypass

.\Installer\Build-Installer.ps1 `
  -PackageZip '.\Release\FOSD-Classic-QWidgets-3.7.7-win64.zip'
```

### 方式二：直接从部署目录一站式打包

脚本会自动调用 `Updater/Pack-Release.ps1` 完成运行库筛选、默认模型校验与 `YZX5.json` 脱敏，再编译生成安装器。附加 `-KeepReleaseZip` 可同时在 `Release/` 保留发行 ZIP：

```powershell
Set-ExecutionPolicy -Scope Process Bypass

.\Installer\Build-Installer.ps1 `
  -SourceDir '.\build\fosd-widgets\deploy\Release' `
  -ModelSourceDir '.\data\Model' `
  -Version '3.6.8' `
  -KeepReleaseZip
```

如果本地没有私有默认模型（例如公开源码环境或仅本地联调验证），可附加 `-SkipBundledModels` 跳过默认模型打包，仅封装脱敏后的运行库、配置模板、样式、文档与更新器：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Installer\Build-Installer.ps1 `
  -SourceDir '.\build\fosd-widgets\deploy\Release' `
  -SkipBundledModels
```

产物默认输出至 `Release/` 目录（已由根目录 `.gitignore` 忽略）：

```text
Release/FOSD-Classic-QWidgets-<version>-win64[-<Label>]-Setup.exe
Release/FOSD-Classic-QWidgets-<version>-win64[-<Label>]-Setup.exe.sha256
```

## 私有数据边界

- 仓库仅跟踪安装器脚本与语言包，不跟踪任何暂存载荷、私有模型或生成的 `.exe` 安装包。
- 打包始终通过暂存临时目录（`%TEMP%\FOSD-Installer-*`）完成并在结束后自动清理，不污染仓库目录。
