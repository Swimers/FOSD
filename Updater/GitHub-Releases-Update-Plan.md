# GitHub Releases 在线更新实施方案

建议采用 **GitHub Releases 同时托管更新清单和 ZIP，上位机通过固定地址检查更新**。无需租服务器，也无需校园网开放入站端口；前提是客户端能访问 GitHub 及其附件下载域名。

本文的核心客户端兼容逻辑、GitHub 发布脚本和本地策略测试已实现。首次真实 Release 上传及跨公网端到端更新仍需在具备 GitHub 发布权限和外网访问的环境验证。以下使用 `3.0.2` 作为示例版本，正式发布时应统一替换为实际版本。

## 1. 更新源与发布结构

项目当前远端仓库为 `Swimers/FOSD`。如果该仓库公开且允许公开安装包，可以直接使用；如果源码仓库私有，建议另建公开的 `FOSD-Updates` 仓库，仅发布安装包。使用独立仓库时，以下地址中的仓库名称也需要同步替换。

每个正式 Release 上传三个附件：

```text
Release: v3.0.2
├── manifest.json
├── FOSD-Classic-QWidgets-3.0.2-win64.zip
└── FOSD-Classic-QWidgets-3.0.2-win64.zip.sha256
```

上位机固定检查以下地址：

```text
https://github.com/Swimers/FOSD/releases/latest/download/manifest.json
```

清单中的安装包地址必须指向具体版本：

```text
https://github.com/Swimers/FOSD/releases/download/v3.0.2/FOSD-Classic-QWidgets-3.0.2-win64.zip
```

发布新版本时，客户端无需修改检查地址，下载的 ZIP 又能明确绑定版本。测试版使用预发布 Release，不作为稳定版更新源；发布正式版本时确认其被设为 Latest。

清单和 ZIP 都放在 Releases，初始地址可以同属 `github.com`，不必将清单放到另一个域名。真正必须兼容的是 GitHub 下载过程中的重定向。

## 2. 清单格式

沿用当前清单结构，无需更改已有的版本和安装逻辑：

```json
{
  "schemaVersion": 1,
  "product": "FOSD-Classic-QWidgets",
  "version": "3.0.2",
  "packageUrl": "https://github.com/Swimers/FOSD/releases/download/v3.0.2/FOSD-Classic-QWidgets-3.0.2-win64.zip",
  "sha256": "<实际ZIP文件的64位SHA256值>",
  "executable": "FOSD-Classic-QWidgets.exe",
  "releaseNotes": "修复已知问题，支持 GitHub Releases 在线更新。"
}
```

实际发布时，ZIP 文件名必须与附件完全一致。当前打包脚本的文件名含标签和时间戳，发布脚本应使用实际文件名生成地址，不可直接套用示例。上面的哈希占位符也必须替换为实际值。

哈希由脚本计算，避免手工填写：

```powershell
(Get-FileHash -LiteralPath '.\Release\实际安装包.zip' -Algorithm SHA256).Hash.ToLowerInvariant()
```

## 3. 当前项目需要修改的代码

| 位置 | 修改内容 |
|---|---|
| `Updater/Updater.Core.psm1` | 已增加经过校验的 GitHub HTTPS 重定向下载，保留现有局域网模式 |
| `Updater/UpdateClient.ps1` | 已使用新下载策略，继续验证产品、版本、大小及 SHA-256 |
| `ui/FOSD-Classic-QWidgets/features/update/UpdateCheckDialog.cpp` | 已允许检查清单时跟随经过校验的 GitHub 重定向 |
| `ui/FOSD-Classic-QWidgets/features/update/UpdateManifest.cpp` | 已识别 GitHub 更新源及同仓库附件地址 |
| `ui/FOSD-Classic-QWidgets/features/update/UpdatePreferences.h/.cpp` | 已设置 GitHub 默认地址并迁移旧的校园网地址 |
| `Updater/Publish-GitHubRelease.ps1` | 已生成含哈希的清单、上传草稿 Release 并回读校验附件 |

下载策略不能简单改成允许任意跳转，应当：

- 初始地址限定为配置的仓库及 Release 路径。
- 最多跟随例如 5 次跳转，每一步都检查 HTTPS 和目标主机。
- 允许已明确支持的附件主机，例如 `release-assets.githubusercontent.com`；拒绝未知主机及 HTTPS 降级。最终允许列表应结合实际下载链路验证，并在 Qt 和 PowerShell 两侧保持一致。
- 完整保留 GitHub 临时签名 URL 的查询参数，每次下载重新取得地址，不将过期的临时地址保存为更新源。
- 保留现有大小限制、下载超时和 SHA-256 校验。

Qt 和 PowerShell 两侧都要调整，否则可能出现窗口能查到更新、更新器却下载失败的情况。

当前使用 Qt 5.12，还需在干净的目标电脑上确认 HTTPS 所需的兼容 TLS 运行库和证书验证正常。不得通过关闭证书验证解决连接问题。

## 4. 发布流程

建议新增 `Updater/Publish-GitHubRelease.ps1`，与当前局域网发布脚本并存。它负责计算哈希、生成清单、创建草稿、上传附件并核对上传结果。

完整发布顺序为：

```text
统一程序版本号
    ↓
构建 Release 并部署依赖
    ↓
Pack-Release.ps1 生成 ZIP
    ↓
生成 GitHub 更新清单
    ↓
创建草稿 Release，上传全部附件
    ↓
核对附件名称、清单版本和哈希
    ↓
发布为正式 Release，并确认 Latest 指向
    ↓
用独立安装目录验证检查、下载和覆盖更新
```

必须同步修改程序自身的版本。方案核对时，根 CMake 的 `FOSD_CLASSIC_VERSION` 默认仍是 `3.0.0`。仅给打包脚本传入 `-Version '3.0.2'` 不会改变 EXE 显示的版本，可能导致更新后反复提示。

可在现有构建目录中配置并构建：

```powershell
cmake -S . -B .\build\fosd-widgets -DFOSD_CLASSIC_VERSION=3.0.2

cmake --build .\build\fosd-widgets `
  --config Release `
  --target FOSD-Classic-QWidgets
```

随后沿用现有打包脚本：

```powershell
.\Updater\Pack-Release.ps1 `
  -SourceDir '.\build\fosd-widgets\bin\Release' `
  -Version '3.0.2' `
  -Label 'FOSD_IMU'
```

新增发布脚本应默认生成草稿，确认附件完整后再发布，避免不完整版本被客户端发现。已发布的版本和附件应保持不变；修复版本通过新的版本号发布。

GitHub 上传凭据只保存在发布电脑或 GitHub Actions Secrets 中；公开下载的客户端不需要 Token。不能将发布凭据打入安装包。

## 5. 上位机行为和旧版本迁移

继续沿用现有界面要求：

```text
启动 → 简单检查窗口 → 展示版本与更新说明
                      ├─ 更新：下载、校验、退出主程序、覆盖、重启
                      └─ 忽略或检查超时：进入主界面
```

设置窗口保留手动检查功能。下载使用独立的较长超时，不受启动检查的短超时影响。

公网检查可以将默认超时由当前 4 秒调整到约 6 秒，并允许用户立即跳过。网络不可达时不能阻止主程序启动。

旧版本需要一次过渡安装。当前客户端拒绝重定向，不能仅修改服务器地址就直接切换到 GitHub。有两种迁移方式：

- 手动安装一次包含 GitHub 下载兼容逻辑的新版本。
- 先通过仍可访问的局域网更新源发布过渡版本，再切换到 GitHub。

已保存的 `http://10.1.47.127:8765/manifest.json` 地址不会因修改默认值自动消失。建议提示用户迁移，并保留用户主动配置的其他局域网地址。

## 6. 验证和实际限制

上线前需要覆盖以下场景：

| 场景 | 预期结果 |
|---|---|
| 清单和 ZIP 经 GitHub 重定向 | 正常检查、下载与更新 |
| 非允许域名、跳转循环、HTTPS 降级 | 拒绝下载 |
| 哈希错误、附件缺失、下载中断 | 原安装保持可用 |
| 新 Release 在检查后发生变化 | 要求重新检查，保留现有版本/哈希绑定机制 |
| 文件占用或覆盖失败 | 使用现有回滚逻辑恢复 |
| 更新成功并重启 | 显示正确版本，不重复提示 |
| GitHub 不可达、用户忽略 | 正常进入主界面 |
| 旧局域网更新源 | 保持原有检查、下载及安装能力 |
| 未安装开发环境的目标电脑 | Qt HTTPS 检查和 PowerShell 下载均可正常执行 |

验证分为本地自动化回归测试与真实 GitHub Release 端到端测试。真实测试应使用独立安装目录，并从实际使用的校园网客户端执行。

校园网能访问 GitHub 网页，不代表一定能下载 Release 附件，需要验证完整下载链路。如果校园网对附件域名访问不稳定，再增加 HTTPS 对象存储镜像。

SHA-256 用于下载完整性校验，不能单独证明发布者身份；后续可增加清单签名和客户端公钥校验。

## 7. 建议实施顺序

1. 已实现公开 Release 更新源、受限重定向和发布脚本，保留局域网模式。
2. 本地策略测试已添加；仍需在可访问 GitHub 的环境完成真实 Release 下载测试。
3. 发布并手动安装一次过渡版本，验证旧地址迁移。
4. 验证下一版本可通过 GitHub 完整更新。
5. 再接入 GitHub Actions 自动发布，按实际网络情况增加镜像源。

当前阶段不需要新增服务器，也不需要更改现有覆盖、备份和回滚机制。
