[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$SourceDir,
    [Parameter(Mandatory = $true)][ValidatePattern('^\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?$')][string]$Version,
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '..\Release'),
    [string]$Product = 'FOSD-Classic-QWidgets',
    [string]$Executable = 'FOSD-Classic-QWidgets.exe',
    [string]$ModelSourceDir = (Join-Path $PSScriptRoot '..\data\Model'),
    [string]$Label = ''
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Import-Module (Join-Path $PSScriptRoot 'Updater.Core.psm1') -Force -DisableNameChecking
Add-Type -AssemblyName System.IO.Compression

if ($env:OS -ne 'Windows_NT' -or $PSVersionTable.PSVersion -lt [version]'5.1') {
    throw 'Release packaging requires Windows PowerShell 5.1+ or PowerShell 7 on Windows.'
}
if ($Product -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') { throw 'Product may contain only letters, digits, dot, underscore and hyphen.' }
if ($Label -and $Label -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,39}$') { throw 'Label may contain only letters, digits, dot, underscore and hyphen.' }
Assert-RelativePath $Executable
if ($Executable -match '[/\\]' -or -not $Executable.EndsWith('.exe', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Executable must be a root-level .exe filename.'
}

$source = [IO.Path]::GetFullPath($SourceDir).TrimEnd('\')
if (-not (Test-Path -LiteralPath $source -PathType Container)) { throw "Deployment directory not found: $source" }
Assert-PlainPath $source
if (-not (Test-Path -LiteralPath (Join-Path $source $Executable) -PathType Leaf)) {
    throw "Deployment directory must contain $Executable at its root."
}

$output = [IO.Path]::GetFullPath($OutputDirectory).TrimEnd('\')
$sourcePrefix = $source + '\'
if ($output.Equals($source, [StringComparison]::OrdinalIgnoreCase) -or
    $output.StartsWith($sourcePrefix, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'OutputDirectory must be outside SourceDir.'
}
if (-not (Test-Path -LiteralPath $output -PathType Container)) { New-Item -ItemType Directory -Path $output -Force | Out-Null }
Assert-PlainPath $output

$timestamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$labelPart = if ($Label) { "-$Label" } else { '' }
$packageRootName = "$Product-$Version-win64$labelPart-$timestamp"
$archiveName = "$packageRootName.zip"
$archivePath = Join-Path $output $archiveName
$checksumPath = "$archivePath.sha256"
if ((Test-Path -LiteralPath $archivePath) -or (Test-Path -LiteralPath $checksumPath)) {
    throw "Output already exists; choose a different Label or remove the previous output: $archivePath"
}

$work = Join-Path ([IO.Path]::GetTempPath()) ('FOSD-Pack-' + [guid]::NewGuid().ToString('N'))
$payload = Join-Path $work $packageRootName
$verifyDir = Join-Path $work 'verify'
$tempArchive = Join-Path $output ('.' + $archiveName + '.' + [guid]::NewGuid().ToString('N') + '.tmp')
$tempChecksum = $checksumPath + '.' + [guid]::NewGuid().ToString('N') + '.tmp'

# Keep Qt's plugin categories intact; ordinary DLLs belong on the loader's
# library search path even if an extra build step emitted them elsewhere.
function Get-ReleasePath([string]$Relative, [IO.FileInfo]$File) {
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

try {
    New-Item -ItemType Directory -Path $payload | Out-Null
    $sourceFiles = @(Get-ChildItem -LiteralPath $source -File -Recurse -Force | Sort-Object FullName)
    $included = [Collections.Generic.List[object]]::new()
    $destinations = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $excludedCount = 0
    $requiredFiles = @(
        'lib/FOSD-Classic-Application.dll', 'lib/Qt5Core.dll', 'lib/Qt5Gui.dll',
        'lib/Qt5Widgets.dll', 'lib/Qt5Network.dll', 'lib/Qt5SerialPort.dll', 'lib/Qt5Sql.dll',
        'lib/plugins/platforms/qwindows.dll', 'lib/plugins/sqldrivers/qsqlite.dll',
        'lib/vtkCommonCore-8.2.dll', 'lib/msvcp140.dll', 'lib/vcruntime140.dll', 'config/core-defaults.ini'
    )

    foreach ($file in $sourceFiles) {
        if ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) { $excludedCount++; continue }
        $relative = $file.FullName.Substring($sourcePrefix.Length).Replace('\', '/')
        $parts = $relative.Split('/')
        $leaf = $parts[-1]
        $include = $true

        if ($parts | Where-Object { $_ -in @('.git', '.vs', '.vscode', 'Testing', 'tests', 'test', 'logs', 'log', 'CrashDumps') }) {
            $include = $false
        }
        elseif ($parts.Count -eq 1 -and $relative -ine $Executable -and $file.Extension -ine '.dll') {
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
        elseif ($file.Extension -ieq '.exe' -and $relative -ine $Executable) { $include = $false }
        elseif ($file.Extension -ieq '.dll' -and (
            $leaf -match '^(?i:Qt5.*d|.*Plugind|qwindowsd|qsqlited)\.dll$' -or
            $leaf -match '^(?i:vtk.*d)\.dll$'
        )) { $include = $false }

        if (-not $include) { $excludedCount++; continue }
        $relative = Get-ReleasePath $relative $file
        if (-not $destinations.Add($relative)) {
            throw "Multiple deployment files map to '$relative'. Rebuild in a clean deployment directory."
        }
        $target = Join-SafePath $payload $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $file.FullName -Destination $target -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $target; Relative = $relative })
    }

    foreach ($helperName in @('UpdateClient.ps1', 'Updater.Core.psm1')) {
        $helperSource = Join-Path $PSScriptRoot $helperName
        if (-not (Test-Path -LiteralPath $helperSource -PathType Leaf)) {
            throw "Required updater helper is missing: $helperSource"
        }
        $helperRelative = "Updater/$helperName"
        $helperTarget = Join-SafePath $payload $helperRelative
        New-Item -ItemType Directory -Path (Split-Path -Parent $helperTarget) -Force | Out-Null
        Copy-Item -LiteralPath $helperSource -Destination $helperTarget -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $helperTarget; Relative = $helperRelative })
    }

    foreach ($required in $requiredFiles) {
        if (-not (Test-Path -LiteralPath (Join-SafePath $payload $required) -PathType Leaf)) {
            throw "Deployment is incomplete; required runtime file is missing: $required. Build FOSD-Classic-QWidgets in Release and use deploy/Release."
        }
    }
    foreach ($modelPath in Get-BundledModelPaths) {
        $modelName = Split-Path -Leaf $modelPath
        $modelSource = Join-SafePath $ModelSourceDir $modelName
        if (-not (Test-Path -LiteralPath $modelSource -PathType Leaf)) {
            throw "Required default model is missing: $modelSource"
        }
        $modelTarget = Join-SafePath $payload $modelPath
        New-Item -ItemType Directory -Path (Split-Path -Parent $modelTarget) -Force | Out-Null
        if ($modelName -ieq 'YZX5.json') {
            # Publish only geometry. referenceNm is a measurement from the local instrument.
            $profile = Get-Content -LiteralPath $modelSource -Raw -Encoding UTF8 | ConvertFrom-Json
            $geometry = [ordered]@{}
            foreach ($key in @('version', 'sensorPos', 'sectionX', 'beta', 'bounds')) {
                $geometry[$key] = $profile.$key
            }
            if ($geometry.version -ne 1 -or $geometry.sensorPos.Count -ne 5 -or $geometry.bounds.Count -ne 2) {
                throw "Invalid five-beam geometry: $modelSource"
            }
            [IO.File]::WriteAllText($modelTarget, ($geometry | ConvertTo-Json -Depth 12 -Compress), [Text.UTF8Encoding]::new($false))
        }
        else {
            Copy-Item -LiteralPath $modelSource -Destination $modelTarget -ErrorAction Stop
        }
        $included.Add([pscustomobject]@{ Source = $modelTarget; Relative = $modelPath })
    }
    foreach ($doc in @('LICENSE', "Release/V$Version.md")) {
        $docSource = Join-Path $PSScriptRoot "../$doc"
        if (-not (Test-Path -LiteralPath $docSource -PathType Leaf)) { continue }
        $relative = if ($doc -eq 'LICENSE') { 'docs/LICENSE' } else { 'docs/RELEASE-NOTES.md' }
        if (-not $destinations.Add($relative)) { throw "Duplicate document: $relative" }
        $target = Join-SafePath $payload $relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
        Copy-Item -LiteralPath $docSource -Destination $target
        $included.Add([pscustomobject]@{ Source = $target; Relative = $relative })
    }
    $guideHtml = Join-Path $PSScriptRoot '../doc/user-guides/解调仪上位机使用指南-V1.0.html'
    if (Test-Path -LiteralPath $guideHtml -PathType Leaf) {
        $guideTarget = Join-SafePath $payload 'docs/user-guide.html'
        if (-not $destinations.Add('docs/user-guide.html')) { throw 'Duplicate document: docs/user-guide.html' }
        New-Item -ItemType Directory -Path (Split-Path -Parent $guideTarget) -Force | Out-Null
        Copy-Item -LiteralPath $guideHtml -Destination $guideTarget -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $guideTarget; Relative = 'docs/user-guide.html' })
    }
    $guideMediaDir = Join-Path $PSScriptRoot '../doc/user-guides/user-guide-media'
    if (Test-Path -LiteralPath $guideMediaDir -PathType Container) {
        foreach ($mediaFile in Get-ChildItem -LiteralPath $guideMediaDir -File | Sort-Object Name) {
            $mediaRel = "docs/user-guide-media/$($mediaFile.Name)"
            if (-not $destinations.Add($mediaRel)) { throw "Duplicate document asset: $mediaRel" }
            $mediaTarget = Join-SafePath $payload $mediaRel
            New-Item -ItemType Directory -Path (Split-Path -Parent $mediaTarget) -Force | Out-Null
            Copy-Item -LiteralPath $mediaFile.FullName -Destination $mediaTarget -ErrorAction Stop
            $included.Add([pscustomobject]@{ Source = $mediaTarget; Relative = $mediaRel })
        }
    }
    $guideDocx = Join-Path $PSScriptRoot '../doc/user-guides/解调仪上位机使用指南-V1.0.docx'
    if (Test-Path -LiteralPath $guideDocx -PathType Leaf) {
        $docxRel = 'docs/解调仪上位机使用指南-V1.0.docx'
        if (-not $destinations.Add($docxRel)) { throw "Duplicate document: $docxRel" }
        $docxTarget = Join-SafePath $payload $docxRel
        New-Item -ItemType Directory -Path (Split-Path -Parent $docxTarget) -Force | Out-Null
        Copy-Item -LiteralPath $guideDocx -Destination $docxTarget -ErrorAction Stop
        $included.Add([pscustomobject]@{ Source = $docxTarget; Relative = $docxRel })
    }
    if ($included.Count -gt 20000) { throw 'Deployment has too many files (maximum 20,000).' }
    [long]$uncompressedBytes = 0
    foreach ($item in $included) { $uncompressedBytes += (Get-Item -LiteralPath $item.Source).Length }
    if ($uncompressedBytes -gt 4GB) { throw 'Uncompressed deployment exceeds 4 GiB.' }

    $buildInfo = [ordered]@{
        schemaVersion = 1
        product = $Product
        version = $Version
        platform = 'win64'
        executable = $Executable
        packagedAtUtc = [DateTime]::UtcNow.ToString('o')
        fileCount = $included.Count + 2
        excludedLocalOrBuildFiles = $excludedCount
    }
    $metadataPath = Join-Path $payload 'config/BUILD-INFO.json'
    [IO.File]::WriteAllText($metadataPath, ($buildInfo | ConvertTo-Json -Depth 4), [Text.UTF8Encoding]::new($false))
    $included.Add([pscustomobject]@{ Source = $metadataPath; Relative = 'config/BUILD-INFO.json' })

    $checksumLines = foreach ($item in $included | Sort-Object Relative) {
        $hash = (Get-FileHash -LiteralPath $item.Source -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $($item.Relative)"
    }
    $checksumFile = Join-Path $payload 'config/SHA256SUMS.txt'
    [IO.File]::WriteAllLines($checksumFile, [string[]]$checksumLines, [Text.UTF8Encoding]::new($false))
    $included.Add([pscustomobject]@{ Source = $checksumFile; Relative = 'config/SHA256SUMS.txt' })

    $stream = [IO.File]::Open($tempArchive, [IO.FileMode]::CreateNew, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    try {
        $zip = [IO.Compression.ZipArchive]::new($stream, [IO.Compression.ZipArchiveMode]::Create, $false)
        try {
            foreach ($item in $included | Sort-Object Relative) {
                $entryName = "$packageRootName/$($item.Relative)"
                $entry = $zip.CreateEntry($entryName, [IO.Compression.CompressionLevel]::Optimal)
                $entry.LastWriteTime = [DateTimeOffset]::UtcNow
                $input = [IO.File]::OpenRead($item.Source)
                $entryStream = $entry.Open()
                try { $input.CopyTo($entryStream) }
                finally { $entryStream.Dispose(); $input.Dispose() }
            }
        }
        finally { $zip.Dispose() }
    }
    finally { $stream.Dispose() }

    if ((Get-Item -LiteralPath $tempArchive).Length -gt 1GB) { throw 'Compressed package exceeds the 1 GiB updater download limit.' }
    $expandedRoot = Expand-UpdateArchive $tempArchive $verifyDir $Executable
    foreach ($item in $included) {
        $verified = Join-SafePath $expandedRoot $item.Relative
        if ((Get-FileHash -LiteralPath $verified -Algorithm SHA256).Hash -ne
            (Get-FileHash -LiteralPath $item.Source -Algorithm SHA256).Hash) {
            throw "ZIP verification failed: $($item.Relative)"
        }
    }

    $packageHash = (Get-FileHash -LiteralPath $tempArchive -Algorithm SHA256).Hash.ToLowerInvariant()
    $checksumBytes = [Text.UTF8Encoding]::new($false).GetBytes("$packageHash  $archiveName`n")
    $checksumStream = [IO.File]::Open($tempChecksum, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try { $checksumStream.Write($checksumBytes, 0, $checksumBytes.Length); $checksumStream.Flush($true) }
    finally { $checksumStream.Dispose() }

    [IO.File]::Move($tempArchive, $archivePath)
    try { [IO.File]::Move($tempChecksum, $checksumPath) }
    catch {
        if ((Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash -eq $packageHash) {
            Remove-Item -LiteralPath $archivePath -Force
        }
        throw
    }

    if ($excludedCount -gt 0) { Write-Warning "Excluded $excludedCount local data, runtime settings, logs, debug or non-application files." }
    [pscustomobject]@{
        Archive = $archivePath
        SHA256 = $packageHash
        FileCount = $included.Count
        ExcludedFileCount = $excludedCount
        SizeBytes = (Get-Item -LiteralPath $archivePath).Length
    }
}
finally {
    foreach ($tempPath in @($tempArchive, $tempChecksum)) {
        if (Test-Path -LiteralPath $tempPath) { Remove-Item -LiteralPath $tempPath -Force -ErrorAction SilentlyContinue }
    }
    Assert-PlainPath $work
    if (Test-Path -LiteralPath $work) { Remove-Item -LiteralPath $work -Recurse -Force }
}
