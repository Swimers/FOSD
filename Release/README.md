# 发行文件与数据边界

**V3.6.8** · [版本说明](V3.6.8.md) · [GitHub Release](https://github.com/Swimers/FOSD/releases/tag/V3.6.8)

## Windows x64 打包

在仓库根目录用 PowerShell 执行。需要已配置的 `fosd-widgets` 预设、Qt 部署工具和 VTK 运行库。请使用干净的构建目录，版本号与目标发行版一致。

```powershell
$version = '3.6.8'
cmake --preset fosd-widgets "-DFOSD_CLASSIC_VERSION:STRING=$version"
cmake --build build/fosd-widgets --config Release --parallel 6
ctest --test-dir build/fosd-widgets -C Release --output-on-failure
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Updater/tests/Run-Tests.ps1
$pkg = & ./Updater/Pack-Release.ps1 -SourceDir build/fosd-widgets/deploy/Release -Version $version -Label FOSD-LibLayout
$pkg
```

打包脚本位于 [Updater/Pack-Release.ps1](../Updater/Pack-Release.ps1)。它从 `data/Model` 读取下表文件，也可通过 `-ModelSourceDir` 指定本地目录。源码仓库不跟踪这些模型。缺文件或 DLL 重名冲突时打包失败。

| 预设 | 包内 data/Model 文件 |
| --- | --- |
| FBG IFE、三通道机翼 IFE | LeftWing2_new.stl |
| YZX 五梁 30 点 IFE | YZX5.stl、YZX5.json |
| IMU B 样条位移、直接曲面 | imu_flat_reference_800x400mm.stl |

发行目录根部仅有启动器 EXE 和子目录。普通 DLL 在 `lib`，Qt 插件保留 `lib/plugins/<类别>` 层级，Qt 路径配置已嵌入应用 DLL。构建信息和逐文件校验表在 `config`，许可证和版本说明在 `docs`。YZX 仅导出 version、sensorPos、sectionX、beta、bounds。实时数据需先无载置零。更新器只补齐缺少的默认模型，已有同名文件保持原样。

## 解压验证

打包脚本自动解压并逐文件校验。再将 ZIP 解压到空目录，确认程序能独立启动。使用下列测试载入五个预设。可选的 UDP 测试需要本地仓库另备含参考波长的完整 YZX 配置和 417 帧记录，操作见 [五梁指南](../tools/yzx/README.md)。

```powershell
$dir = Join-Path $env:TEMP ([guid]::NewGuid().ToString())
Expand-Archive -LiteralPath $pkg.Archive -DestinationPath $dir
$env:FOSD_BUNDLE_ROOT = (Get-ChildItem $dir -Directory | Select-Object -First 1).FullName
$env:YZX_UDP_ROOT = (Get-Location).Path
& ./build/fosd-widgets/bin/Release/test_workbench_main.exe bundledModels yzxUdpLoopback -o build/bundle-tests.txt,txt
Get-Content build/bundle-tests.txt
```

[GitHub 发布及更新流程](../Updater/README.md)

## 数据边界

本仓库以公开源码交流为目的，不再跟踪历史 FOSD 主程序 ZIP 或对应的校验文件。本地发行文件仍保留；历史包已退出 Git 跟踪，不应重新强制添加。

发布新二进制前，需要单独审阅模型、点阵、标定、采集记录、运行配置、调试符号及内嵌资源。源码路径检查通过不代表二进制已经完成保密审查。

保留的 `MPWavelengthSimulator-win64-20261105.zip` 是合成波长发包工具；本次检查未发现其包含识别出的模型、点阵数据。源码位于 `tools/mp-wavelength-simulator`。

构建与预设见 [构建说明](../doc/user-guides/build-presets.md)，公开前检查及历史重写后的协作说明见 [私有数据边界](../doc/architecture/private-data-boundary.md)。
