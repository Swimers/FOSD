[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$PackagePath,
    [Parameter(Mandatory = $true)][ValidatePattern('^\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?$')][string]$Version,
    [string]$Repository = (Join-Path $PSScriptRoot 'Repository'),
    [string]$Product = 'FOSD-Classic-QWidgets',
    [string]$Executable = 'FOSD-Classic-QWidgets.exe',
    [string]$ReleaseNotes = ''
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Import-Module (Join-Path $PSScriptRoot 'Updater.Core.psm1') -Force -DisableNameChecking
Assert-RelativePath $Executable
if ($Executable -match '[/\\]' -or -not $Executable.EndsWith('.exe', [StringComparison]::OrdinalIgnoreCase)) { throw 'Executable must be a root-level .exe filename.' }
if ($ReleaseNotes.Length -gt 8000) { throw 'ReleaseNotes cannot exceed 8,000 characters.' }
$repositoryPath = [IO.Path]::GetFullPath($Repository)
Assert-PlainPath $repositoryPath
$package = (Get-Item -LiteralPath $PackagePath -ErrorAction Stop).FullName
Assert-PlainPath $package
$packages = Join-Path $repositoryPath 'packages'
Assert-PlainPath $packages
New-Item -ItemType Directory -Path $packages -Force | Out-Null
$lockPath = Join-Path $repositoryPath 'publish.lock'
Assert-PlainPath $lockPath
$lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
$scratch = Join-Path $repositoryPath ('publish-' + [guid]::NewGuid().ToString('N'))
try {
    New-Item -ItemType Directory -Path $scratch | Out-Null
    $copy = Join-Path $scratch 'package.zip'
    Copy-Item -LiteralPath $package -Destination $copy
    if ((Get-Item -LiteralPath $copy).Length -gt 1GB) { throw 'Package exceeds 1 GiB download limit.' }
    $null = Expand-UpdateArchive $copy (Join-Path $scratch 'extract') $Executable
    $hash = (Get-FileHash -LiteralPath $copy -Algorithm SHA256).Hash.ToLowerInvariant()
    $destination = Join-SafePath $packages ($hash + '.zip')
    if (Test-Path -LiteralPath $destination) {
        if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ine $hash) { throw 'Existing immutable package was modified.' }
    }
    else { [IO.File]::Move($copy, $destination) }
    $manifest = [ordered]@{
        schemaVersion = 1; product = $Product; version = $Version
        packageUrl = 'packages/' + $hash + '.zip'; sha256 = $hash; executable = $Executable
    }
    if (-not [string]::IsNullOrWhiteSpace($ReleaseNotes)) { $manifest.releaseNotes = $ReleaseNotes.Trim() }
    Write-UpdateJson (Join-Path $repositoryPath 'manifest.json') $manifest
    [pscustomobject]@{ Manifest = (Join-Path $repositoryPath 'manifest.json'); Version = $Version; SHA256 = $hash }
}
finally {
    $lock.Dispose()
    # The random scratch directory is constructed directly under the verified repository.
    Assert-PlainPath $scratch
    if (Test-Path -LiteralPath $scratch) { Remove-Item -LiteralPath $scratch -Recurse -Force }
}
