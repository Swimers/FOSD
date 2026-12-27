[CmdletBinding(DefaultParameterSetName = 'FromDeploy')]
param(
    [Parameter(Mandatory = $true, ParameterSetName = 'FromZip')]
    [string]$PackageZip,

    [Parameter(ParameterSetName = 'FromDeploy')]
    [string]$SourceDir = '',

    [Parameter(ParameterSetName = 'FromDeploy')]
    [string]$ModelSourceDir = '',

    [Parameter(ParameterSetName = 'FromDeploy')]
    [switch]$KeepReleaseZip,

    [Parameter(ParameterSetName = 'FromDeploy')]
    [switch]$SkipBundledModels,

    [ValidatePattern('^$|^\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?$')]
    [string]$Version = '',

    [string]$OutputDirectory = '',
    [string]$Product = 'FOSD-Classic-QWidgets',
    [string]$Executable = 'FOSD-Classic-QWidgets.exe',
    [string]$Label = '',
    [string]$IsccPath = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

if (-not $SourceDir) { $SourceDir = Join-Path $PSScriptRoot '..\build\fosd-widgets\deploy\Release' }
if (-not $ModelSourceDir) { $ModelSourceDir = Join-Path $PSScriptRoot '..\data\Model' }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $PSScriptRoot '..\Release' }

$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$updaterDir = Join-Path $repoRoot 'Updater'
Import-Module (Join-Path $updaterDir 'Updater.Core.psm1') -Force -DisableNameChecking

if ($env:OS -ne 'Windows_NT' -or $PSVersionTable.PSVersion -lt [version]'5.1') {
    throw 'Installer packaging requires Windows PowerShell 5.1+ or PowerShell 7 on Windows.'
}
if ($Product -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') {
    throw 'Product may contain only letters, digits, dot, underscore and hyphen.'
}
if ($Label -and $Label -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,39}$') {
    throw 'Label may contain only letters, digits, dot, underscore and hyphen.'
}
Assert-RelativePath $Executable
if ($Executable -match '[/\\]' -or -not $Executable.EndsWith('.exe', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Executable must be a root-level .exe filename.'
}

function Resolve-IsccPath([string]$ExplicitPath) {
    if ($ExplicitPath) {
        $resolved = [IO.Path]::GetFullPath($ExplicitPath)
        if (-not (Test-Path -LiteralPath $resolved -PathType Leaf)) {
            throw "ISCC.exe not found at explicit path: $resolved"
        }
        return $resolved
    }
    if ($env:INNO_SETUP_ISCC -and (Test-Path -LiteralPath $env:INNO_SETUP_ISCC -PathType Leaf)) {
        return [IO.Path]::GetFullPath($env:INNO_SETUP_ISCC)
    }
    $cmd = Get-Command 'ISCC.exe' -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }

    $candidates = @(
        'D:\AppData\InnoSetup\ISCC.exe',
        (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe'),
        (Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe')
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate -PathType Leaf)) {
            return $candidate
        }
    }
    throw 'Inno Setup 6 compiler (ISCC.exe) not found. Install Inno Setup 6 or pass -IsccPath / set $env:INNO_SETUP_ISCC.'
}

function Resolve-ProjectVersion([string]$Root) {
    $cmakeFile = Join-Path $Root 'CMakeLists.txt'
    if (Test-Path -LiteralPath $cmakeFile -PathType Leaf) {
        $content = Get-Content -LiteralPath $cmakeFile -Raw -Encoding UTF8
        if ($content -match 'project\s*\(\s*FOSD\s+VERSION\s+(\d+\.\d+\.\d+)') {
            return $Matches[1]
        }
    }
    return '3.6.8'
}

function ConvertTo-NumericVersion([string]$SemVer) {
    if ($SemVer -match '^(\d+\.\d+\.\d+)') {
        return "$($Matches[1]).0"
    }
    throw "Cannot extract numeric major.minor.patch from version: $SemVer"
}

$iscc = Resolve-IsccPath $IsccPath
$issScript = Join-Path $PSScriptRoot 'FOSD-Classic-QWidgets.iss'
$iconFile = Join-Path $repoRoot 'ui\FOSD-Classic-QWidgets\resources\icons\xidian.ico'
$licenseFile = Join-Path $repoRoot 'LICENSE'
$chineseIsl = Join-Path $PSScriptRoot 'languages\ChineseSimplified.isl'

foreach ($requiredAsset in @($issScript, $iconFile, $licenseFile, $chineseIsl)) {
    if (-not (Test-Path -LiteralPath $requiredAsset -PathType Leaf)) {
        throw "Required installer asset is missing: $requiredAsset"
    }
}

$output = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\')
if (-not (Test-Path -LiteralPath $output -PathType Container)) {
    New-Item -ItemType Directory -Path $output -Force | Out-Null
}
Assert-PlainPath $output

function Get-NormalizedReleasePath([string]$Relative, [IO.FileInfo]$File) {
    $top = $Relative.Split('/')[0]
    if ($top -ieq 'lib') { return $Relative }
    if ($top -in @('bearer', 'iconengines', 'imageformats', 'platforms', 'platformthemes',
                   'printsupport', 'sqldrivers', 'styles', 'tls')) {
        return "lib/plugins/$Relative"
    }
    if ($top -in @('plugins', 'translations')) { return "lib/$Relative" }
    if ($File.Extension -ieq '.dll') { return "lib/$($File.Name)" }
    return $Relative
}

function Stage-DeployWithoutModels([string]$Source, [string]$Payload, [string]$Root,
                                   [string]$UpdaterRoot, [string]$ProductName,
                                   [string]$ExeName, [string]$AppVer) {
    $sourcePrefix = $Source + '\'
    $sourceFiles = @(Get-ChildItem -LiteralPath $Source -File -Recurse -Force | Sort-Object FullName)
    $included = [Collections.Generic.List[object]]::new()
    $destinations = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $excludedCount = 0

    foreach ($file in $sourceFiles) {
        if ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) { $excludedCount++; continue }
        $relative = $file.FullName.Substring($sourcePrefix.Length).Replace('\', '/')
        $parts = $relative.Split('/')
        $leaf = $parts[-1]
        $include = $true

        if ($parts | Where-Object { $_ -in @('.git', '.vs', '.vscode', 'Testing', 'tests', 'test', 'logs', 'log', 'CrashDumps') }) {
            $include = $false
        }
        elseif ($parts.Count -eq 1 -and $relative -ine $ExeName -and $file.Extension -ine '.dll') {
            $include = $false
        }
        elseif ($parts[0] -ieq 'Updater') { $include = $false }
        elseif ($relative -ieq 'config/core-defaults.ini') { $include = $true }
        elseif ($parts[0] -ieq 'config' -or $leaf -ieq 'parameters.ini' -or $leaf -ieq 'BUILD-INFO.json' -or $leaf -ieq 'SHA256SUMS.txt') {
            $include = $false
        }
        elseif ($parts[0] -ieq 'data') {
            $include = ($relative -match '^data/QSS/[^/]+$' -and
                ($file.Extension -ieq '.qss' -or $leaf -ieq 'LICENSE'))
        }
        elseif ($file.Extension -match '^(?i:\.pdb|\.ilk|\.exp|\.lib|\.obj|\.idb|\.pch|\.log|\.dmp|\.csv|\.db|\.sqlite|\.stl|\.stp|\.step|\.raw)$' -or
            $leaf -match '^(?i:parameters\.ini|.*\.sha256)$' -or $leaf -match '(?i)(?:benchmark|coverage|crash|trace)') {
            $include = $false
        }
        elseif ($file.Extension -ieq '.exe' -and $relative -ine $ExeName) { $include = $false }
        elseif ($file.Extension -ieq '.dll' -and (
            $leaf -match '^(?i:Qt6.*d|.*Plugind|qwindowsd|qsqlited)\.dll$' -or
            $leaf -match '^(?i:vtk.*d)\.dll$'
        )) { $include = $false }

        if (-not $include) { $excludedCount++; continue }
        $relative = Get-NormalizedReleasePath $relative $file
        if (-not $destinations.Add($relative)) {
            throw "Multiple deployment files map to '$relative'. Rebuild in a clean deployment directory."
        }
        $target = Join-SafePath $Payload $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $target -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $target; Relative = $relative })
    }

    foreach ($helperName in @('UpdateClient.ps1', 'Updater.Core.psm1')) {
        $helperSource = Join-Path $UpdaterRoot $helperName
        if (-not (Test-Path -LiteralPath $helperSource -PathType Leaf)) {
            throw "Required updater helper is missing: $helperSource"
        }
        $helperRelative = "Updater/$helperName"
        $helperTarget = Join-SafePath $Payload $helperRelative
        New-Item -ItemType Directory -Path (Split-Path -Parent $helperTarget) -Force | Out-Null
        Copy-Item -LiteralPath $helperSource -Destination $helperTarget -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $helperTarget; Relative = $helperRelative })
    }

    foreach ($doc in @('LICENSE', "Release/V$AppVer.md")) {
        $docSource = Join-Path $Root $doc
        if (-not (Test-Path -LiteralPath $docSource -PathType Leaf)) { continue }
        $relative = if ($doc -eq 'LICENSE') { 'docs/LICENSE' } else { 'docs/RELEASE-NOTES.md' }
        if (-not $destinations.Add($relative)) { throw "Duplicate document: $relative" }
        $target = Join-SafePath $Payload $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $docSource -Destination $target -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $target; Relative = $relative })
    }

    $guideHtml = Join-Path $Root 'doc\user-guides\解调仪上位机使用指南-V1.0.html'
    if (Test-Path -LiteralPath $guideHtml -PathType Leaf) {
        $guideTarget = Join-SafePath $Payload 'docs/user-guide.html'
        New-Item -ItemType Directory -Path (Split-Path -Parent $guideTarget) -Force | Out-Null
        Copy-Item -LiteralPath $guideHtml -Destination $guideTarget -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $guideTarget; Relative = 'docs/user-guide.html' })
    }
    $guideMediaDir = Join-Path $Root 'doc\user-guides\user-guide-media'
    if (Test-Path -LiteralPath $guideMediaDir -PathType Container) {
        foreach ($mediaFile in Get-ChildItem -LiteralPath $guideMediaDir -File | Sort-Object Name) {
            $mediaRel = "docs/user-guide-media/$($mediaFile.Name)"
            $mediaTarget = Join-SafePath $Payload $mediaRel
            New-Item -ItemType Directory -Path (Split-Path -Parent $mediaTarget) -Force | Out-Null
            Copy-Item -LiteralPath $mediaFile.FullName -Destination $mediaTarget -ErrorAction Stop
            $included.Add([pscustomobject]@{ Source = $mediaTarget; Relative = $mediaRel })
        }
    }

    $buildInfo = [ordered]@{
        schemaVersion = 1
        product = $ProductName
        version = $AppVer
        platform = 'win64'
        executable = $ExeName
        bundledModels = $false
        packagedAtUtc = [DateTime]::UtcNow.ToString('o')
        fileCount = $included.Count + 2
        excludedLocalOrBuildFiles = $excludedCount
    }
    $metadataPath = Join-Path $Payload 'config\BUILD-INFO.json'
    New-Item -ItemType Directory -Path (Split-Path -Parent $metadataPath) -Force | Out-Null
    [IO.File]::WriteAllText($metadataPath, ($buildInfo | ConvertTo-Json -Depth 4), [Text.UTF8Encoding]::new($false))
    $included.Add([pscustomobject]@{ Source = $metadataPath; Relative = 'config/BUILD-INFO.json' })

    $checksumLines = foreach ($item in $included | Sort-Object Relative) {
        $hash = (Get-FileHash -LiteralPath $item.Source -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $($item.Relative)"
    }
    $checksumFile = Join-Path $Payload 'config\SHA256SUMS.txt'
    [IO.File]::WriteAllLines($checksumFile, [string[]]$checksumLines, [Text.UTF8Encoding]::new($false))
    if ($excludedCount -gt 0) {
        Write-Warning "Excluded $excludedCount local data, runtime settings, logs, debug or non-application files."
    }
}

$work = Join-Path ([IO.Path]::GetTempPath()) ('FOSD-Installer-' + [guid]::NewGuid().ToString('N'))
$extractDir = Join-Path $work 'payload'
$packOutDir = Join-Path $work 'pack'
$compileOutDir = Join-Path $work 'out'
$tempSetup = $null
$tempChecksum = $null

try {
    New-Item -ItemType Directory -Path $work, $extractDir, $compileOutDir -Force | Out-Null

    $resolvedZip = $null
    $createdZipInfo = $null
    $payloadRoot = $null

    if ($PSCmdlet.ParameterSetName -eq 'FromZip') {
        $resolvedZip = [IO.Path]::GetFullPath($PackageZip)
        if (-not (Test-Path -LiteralPath $resolvedZip -PathType Leaf)) {
            throw "Release package ZIP not found: $resolvedZip"
        }
        Assert-PlainPath $resolvedZip
        Write-Host "Staging verified release payload from $resolvedZip ..."
        $payloadRoot = Expand-UpdateArchive $resolvedZip $extractDir $Executable
    }
    else {
        $resolvedSource = [IO.Path]::GetFullPath($SourceDir).TrimEnd('\')
        if (-not (Test-Path -LiteralPath $resolvedSource -PathType Container)) {
            throw "Deployment directory not found: $resolvedSource"
        }
        Assert-PlainPath $resolvedSource

        if (-not $Version) {
            $exePath = Join-Path $resolvedSource $Executable
            if (Test-Path -LiteralPath $exePath -PathType Leaf) {
                $fileVer = (Get-Item -LiteralPath $exePath).VersionInfo.ProductVersion
                if ($fileVer -and $fileVer -match '^\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?$') {
                    $Version = $fileVer
                }
            }
            if (-not $Version) { $Version = Resolve-ProjectVersion $repoRoot }
        }

        if ($SkipBundledModels) {
            if ($KeepReleaseZip) {
                throw '-KeepReleaseZip cannot be combined with -SkipBundledModels.'
            }
            Write-Host "Staging sanitized model-free deployment from $resolvedSource for version $Version ..."
            Stage-DeployWithoutModels $resolvedSource $extractDir $repoRoot $updaterDir $Product $Executable $Version
            $payloadRoot = $extractDir
        }
        else {
            $zipOutputDir = if ($KeepReleaseZip) { $output } else { $packOutDir }
            New-Item -ItemType Directory -Path $zipOutputDir -Force | Out-Null
            $packScript = Join-Path $updaterDir 'Pack-Release.ps1'
            $packArgs = @{
                SourceDir       = $resolvedSource
                Version         = $Version
                OutputDirectory = $zipOutputDir
                Product         = $Product
                Executable      = $Executable
                ModelSourceDir  = $ModelSourceDir
            }
            if ($Label) { $packArgs.Label = $Label }
            Write-Host "Running Pack-Release.ps1 for version $Version ..."
            $createdZipInfo = & $packScript @packArgs
            $resolvedZip = $createdZipInfo.Archive
            Write-Host "Staging verified release payload from $resolvedZip ..."
            $payloadRoot = Expand-UpdateArchive $resolvedZip $extractDir $Executable
        }
    }

    $buildInfoPath = Join-Path $payloadRoot 'config\BUILD-INFO.json'
    if (-not $Version -and (Test-Path -LiteralPath $buildInfoPath -PathType Leaf)) {
        $buildInfo = Get-Content -LiteralPath $buildInfoPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($buildInfo.version -and $buildInfo.version -match '^\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?$') {
            $Version = [string]$buildInfo.version
        }
    }
    if (-not $Version) {
        $Version = Resolve-ProjectVersion $repoRoot
    }

    $requiredRuntime = @(
        $Executable,
        'lib/FOSD-Classic-Application.dll',
        'lib/Qt6Core.dll',
        'lib/Qt6Widgets.dll',
        'lib/plugins/platforms/qwindows.dll',
        'lib/vtkCommonCore-9.7.dll',
        'config/core-defaults.ini',
        'Updater/UpdateClient.ps1',
        'Updater/Updater.Core.psm1'
    )
    foreach ($rel in $requiredRuntime) {
        $full = Join-SafePath $payloadRoot $rel
        if (-not (Test-Path -LiteralPath $full -PathType Leaf)) {
            throw "Release payload is incomplete; missing required file: $rel"
        }
    }

    # Ensure no local user settings slip into the installer payload.
    $userParams = Join-Path $payloadRoot 'config\parameters.ini'
    if (Test-Path -LiteralPath $userParams -PathType Leaf) {
        Remove-Item -LiteralPath $userParams -Force
    }

    $numericVersion = ConvertTo-NumericVersion $Version
    $labelPart = if ($Label) { "-$Label" } else { '' }
    $baseName = "$Product-$Version-win64$labelPart-Setup"
    $setupFileName = "$baseName.exe"
    $finalSetupPath = Join-Path $output $setupFileName
    $finalChecksumPath = "$finalSetupPath.sha256"

    if ((Test-Path -LiteralPath $finalSetupPath) -or (Test-Path -LiteralPath $finalChecksumPath)) {
        throw "Output already exists; choose a different -Label or remove the previous output: $finalSetupPath"
    }

    Write-Host "Compiling installer $setupFileName with $iscc ..."
    $isccArgs = @(
        "/DAppVersion=$Version",
        "/DNumericVersion=$numericVersion",
        "/DAppProduct=$Product",
        "/DAppExeName=$Executable",
        "/DPayloadDir=$payloadRoot",
        "/DOutputDir=$compileOutDir",
        "/DOutputBaseFilename=$baseName",
        "/DAppIcon=$iconFile",
        "/DLicenseFile=$licenseFile",
        $issScript
    )
    & $iscc @isccArgs
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC.exe failed with exit code $LASTEXITCODE"
    }

    $compiledSetup = Join-Path $compileOutDir $setupFileName
    if (-not (Test-Path -LiteralPath $compiledSetup -PathType Leaf)) {
        throw "Compiled installer was not created: $compiledSetup"
    }

    $setupHash = (Get-FileHash -LiteralPath $compiledSetup -Algorithm SHA256).Hash.ToLowerInvariant()
    $tempSetup = Join-Path $output ('.' + $setupFileName + '.' + [guid]::NewGuid().ToString('N') + '.tmp')
    $tempChecksum = $finalChecksumPath + '.' + [guid]::NewGuid().ToString('N') + '.tmp'

    Copy-Item -LiteralPath $compiledSetup -Destination $tempSetup -ErrorAction Stop
    $checksumBytes = [Text.UTF8Encoding]::new($false).GetBytes("$setupHash  $setupFileName`n")
    $checksumStream = [IO.File]::Open($tempChecksum, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try {
        $checksumStream.Write($checksumBytes, 0, $checksumBytes.Length)
        $checksumStream.Flush($true)
    }
    finally {
        $checksumStream.Dispose()
    }

    [IO.File]::Move($tempSetup, $finalSetupPath)
    $tempSetup = $null
    try {
        [IO.File]::Move($tempChecksum, $finalChecksumPath)
        $tempChecksum = $null
    }
    catch {
        if ((Test-Path -LiteralPath $finalSetupPath) -and
            (Get-FileHash -LiteralPath $finalSetupPath -Algorithm SHA256).Hash.ToLowerInvariant() -eq $setupHash) {
            Remove-Item -LiteralPath $finalSetupPath -Force
        }
        throw
    }

    $result = [ordered]@{
        Installer     = $finalSetupPath
        ChecksumFile  = $finalChecksumPath
        SHA256        = $setupHash
        Version       = $Version
        SizeBytes     = (Get-Item -LiteralPath $finalSetupPath).Length
        SourcePackage = if ($PSCmdlet.ParameterSetName -eq 'FromZip' -or $KeepReleaseZip) { $resolvedZip } else { '(temporary)' }
        IsccPath      = $iscc
    }
    [pscustomobject]$result
}
finally {
    foreach ($tempPath in @($tempSetup, $tempChecksum)) {
        if ($tempPath -and (Test-Path -LiteralPath $tempPath)) {
            Remove-Item -LiteralPath $tempPath -Force -ErrorAction SilentlyContinue
        }
    }
    Assert-PlainPath $work
    if (Test-Path -LiteralPath $work) {
        Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
    }
}
