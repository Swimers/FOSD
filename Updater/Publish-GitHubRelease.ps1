[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$PackagePath,
    [Parameter(Mandatory = $true)][ValidatePattern('^\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?$')][string]$Version,
    [string]$GitHubRepository = 'Swimers/FOSD',
    [string]$Product = 'FOSD-Classic-QWidgets',
    [string]$Executable = 'FOSD-Classic-QWidgets.exe',
    [string]$Tag = '',
    [string]$ReleaseNotes = '',
    [switch]$Publish,
    [switch]$Prerelease
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Import-Module (Join-Path $PSScriptRoot 'Updater.Core.psm1') -Force -DisableNameChecking

if ($GitHubRepository -notmatch '^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$') {
    throw 'GitHubRepository must use owner/repository format.'
}
if ($Product -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$') {
    throw 'Product may contain only letters, digits, dot, underscore and hyphen.'
}
if ($ReleaseNotes.Length -gt 8000) { throw 'ReleaseNotes cannot exceed 8,000 characters.' }
if ($Tag -and $Tag -notmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$') {
    throw 'Tag may contain only letters, digits, dot, underscore and hyphen.'
}
Assert-RelativePath $Executable
if ($Executable -match '[/\\]' -or -not $Executable.EndsWith('.exe', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Executable must be a root-level .exe filename.'
}

$gh = Get-Command 'gh' -ErrorAction SilentlyContinue
if (-not $gh) { throw 'GitHub CLI (gh) is required. Install it and run gh auth login first.' }
$package = (Get-Item -LiteralPath $PackagePath -ErrorAction Stop).FullName
Assert-PlainPath $package
if ((Get-Item -LiteralPath $package).Length -gt 1GB) { throw 'Package exceeds 1 GiB download limit.' }
if (-not (Test-Path -LiteralPath $package -PathType Leaf)) { throw "Package not found: $PackagePath" }

$tag = if ($Tag) { $Tag } else { 'v' + $Version }
$assetName = "$Product-$Version-win64.zip"
$tempRoot = Join-Path ([IO.Path]::GetTempPath()) ('FOSD-GitHub-release-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tempRoot | Out-Null
Assert-PlainPath $tempRoot
try {
    $null = Expand-UpdateArchive $package (Join-Path $tempRoot 'verify') $Executable
    $stagedPackage = Join-Path $tempRoot $assetName
    Copy-Item -LiteralPath $package -Destination $stagedPackage -ErrorAction Stop
    $hash = (Get-FileHash -LiteralPath $stagedPackage -Algorithm SHA256).Hash.ToLowerInvariant()
    $checksumPath = $stagedPackage + '.sha256'
    [IO.File]::WriteAllText($checksumPath, "$hash  $assetName`n", [Text.UTF8Encoding]::new($false))

    $tagRef = & $gh.Source api "repos/$GitHubRepository/git/ref/tags/$tag" 2>$null
    if ($LASTEXITCODE -ne 0) {
        throw "GitHub tag '$tag' does not exist. Create and push the version tag before publishing its release."
    }
    $null = $tagRef
    $existingRelease = & $gh.Source release view $tag --repo $GitHubRepository --json tagName 2>$null
    if ($LASTEXITCODE -eq 0) {
        throw "Release '$tag' already exists. Releases and their assets are immutable; publish a new version instead."
    }

    $manifest = [ordered]@{
        schemaVersion = 1
        product = $Product
        version = $Version
        packageUrl = "https://github.com/$GitHubRepository/releases/download/$tag/$assetName"
        sha256 = $hash
        executable = $Executable
    }
    if (-not [string]::IsNullOrWhiteSpace($ReleaseNotes)) {
        $manifest.releaseNotes = $ReleaseNotes.Trim()
    }
    $manifestPath = Join-Path $tempRoot 'manifest.json'
    [IO.File]::WriteAllText($manifestPath, ($manifest | ConvertTo-Json -Depth 5), [Text.UTF8Encoding]::new($false))

    $notesPath = Join-Path $tempRoot 'release-notes.md'
    [IO.File]::WriteAllText($notesPath, $ReleaseNotes.Trim(), [Text.UTF8Encoding]::new($false))
    $arguments = @('release', 'create', $tag, $manifestPath, $stagedPackage, $checksumPath,
                   '--repo', $GitHubRepository, '--verify-tag', '--title', "$Product $Version", '--notes-file', $notesPath)
    if (-not $Publish) { $arguments += '--draft' }
    if ($Prerelease) { $arguments += '--prerelease' }
    & $gh.Source @arguments
    if ($LASTEXITCODE -ne 0) { throw "gh release create failed with exit code $LASTEXITCODE." }

    $releaseJson = & $gh.Source release view $tag --repo $GitHubRepository `
        --json tagName,isDraft,isPrerelease,url,assets
    if ($LASTEXITCODE -ne 0) { throw 'Release was created but could not be read back for verification.' }
    $release = $releaseJson | ConvertFrom-Json
    $uploaded = @($release.assets | ForEach-Object { $_.name })
    foreach ($requiredAsset in @('manifest.json', $assetName, [IO.Path]::GetFileName($checksumPath))) {
        if ($requiredAsset -notin $uploaded) { throw "Release verification failed; missing asset: $requiredAsset" }
    }
    $downloadDir = Join-Path $tempRoot 'downloaded-release'
    New-Item -ItemType Directory -Path $downloadDir | Out-Null
    & $gh.Source release download $tag --repo $GitHubRepository --dir $downloadDir
    if ($LASTEXITCODE -ne 0) { throw 'Release assets were created but could not be downloaded for verification.' }
    $downloadedPackage = Join-Path $downloadDir $assetName
    $downloadedManifest = Join-Path $downloadDir 'manifest.json'
    $downloadedChecksum = Join-Path $downloadDir ([IO.Path]::GetFileName($checksumPath))
    if (-not (Test-Path -LiteralPath $downloadedPackage -PathType Leaf) -or
        -not (Test-Path -LiteralPath $downloadedManifest -PathType Leaf) -or
        -not (Test-Path -LiteralPath $downloadedChecksum -PathType Leaf)) {
        throw 'Release download verification failed; one or more assets are missing.'
    }
    if ((Get-FileHash -LiteralPath $downloadedPackage -Algorithm SHA256).Hash -ine $hash) {
        throw 'Uploaded package SHA-256 does not match the source archive.'
    }
    $remoteManifest = Get-Content -LiteralPath $downloadedManifest -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($remoteManifest.product -cne $Product -or $remoteManifest.version -cne $Version -or
        $remoteManifest.packageUrl -cne $manifest.packageUrl -or $remoteManifest.sha256 -ine $hash) {
        throw 'Uploaded manifest does not match the release package.'
    }
    if ((Get-Content -LiteralPath $downloadedChecksum -Raw -Encoding UTF8).Trim() -cne "$hash  $assetName") {
        throw 'Uploaded SHA-256 sidecar does not match the release package.'
    }
    [pscustomobject]@{
        Repository = $GitHubRepository
        Tag = $tag
        Draft = [bool]$release.isDraft
        URL = $release.url
        ManifestURL = "https://github.com/$GitHubRepository/releases/latest/download/manifest.json"
        PackageURL = $manifest.packageUrl
        SHA256 = $hash
        Assets = $uploaded
    }
}
finally {
    Assert-PlainPath $tempRoot
    if (Test-Path -LiteralPath $tempRoot) { Remove-Item -LiteralPath $tempRoot -Recurse -Force }
}
