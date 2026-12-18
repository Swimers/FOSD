# Agent 发布流程

目标仓库是 `Swimers/FOSD`，正式版使用 `V<版本>` 标签。构建环境、部署及网页上传的完整命令见 [Updater README](README.md)。执行前确认用户本次授权涵盖的范围（构建、推送、上传草稿、公开发布）。

1. 核对 `git status`、`git remote -v`、远端 `main` 与 `gh auth status`。确认目标版本高于当前正式版、同名 tag/Release 不存在。改 `FOSD_CLASSIC_VERSION`，准备与本次提交一致的用户可见发行说明。
2. 在版本专用构建目录配置 `fosd-widgets` 预设，编译 Release，运行 `test_update_features` 和 `Updater/tests/Run-Tests.ps1`。用 `Pack-Release.ps1 -SourceDir $deploy -Version $version` 打包（`$deploy` 为该构建目录下的 `deploy/Release`）。保存返回的 `Archive` 与 `SHA256`；检查所有 DLL 位于 `lib/`、ZIP 仅包含允许的两个 STL，并在干净目录启动 EXE。
3. 将对应提交合入并推送到 `main`，在同一个提交上打注释标签并只推送该标签。用 `git ls-remote origin "refs/tags/$tag^{}"` 核对远端标签解析出的提交。不要把 ZIP、日志或构建目录加入 Git。
4. 执行 `.\Updater\Publish-GitHubRelease.ps1 -PackagePath $package.Archive -Version $version -Tag $tag -GitHubRepository Swimers/FOSD -ReleaseNotes $notes`。默认是草稿。核对 Release 地址、正文、三个附件与回传哈希。有明确公开发布授权且验证通过时，再执行 `gh release edit $tag --repo Swimers/FOSD --draft=false --latest`。只有历史说明的 Release 不设为 Latest。
5. 发布后用匿名请求访问 `/releases/latest/download/manifest.json`，核对版本和说明，下载并比对 SHA-256，再在旧版测试副本触发更新。报告提交 SHA、标签、Release 地址、包哈希和实际验证结果；若仅创建草稿，明确公网更新尚未验证。
