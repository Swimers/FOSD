[CmdletBinding(DefaultParameterSetName = 'Update')]
param(
    [Parameter(Mandatory = $true, ParameterSetName = 'Update')]
    [Parameter(Mandatory = $true, ParameterSetName = 'ReadManifest')][uri]$ManifestUrl,
    [Parameter(Mandatory = $true, ParameterSetName = 'Update')]
    [Parameter(Mandatory = $true, ParameterSetName = 'Recover')][string]$InstallDir,
    [Parameter(Mandatory = $true, ParameterSetName = 'ReadManifest')][switch]$ReadManifest,
    [Parameter(Mandatory = $true, ParameterSetName = 'Recover')][switch]$Recover,
    [string]$Product = 'FOSD-Classic-QWidgets',
    [string]$Executable = 'FOSD-Classic-QWidgets.exe',
    [switch]$AllowInsecureHttp,
    [switch]$ForceStop,
    [switch]$StartAfterUpdate,
    [string]$ExpectedVersion,
    [string]$ExpectedSha256,
    [Parameter(ParameterSetName = 'Update')][switch]$CheckOnly,
    [ValidateRange(1, 300)][int]$GracefulCloseSeconds = 20
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Import-Module (Join-Path $PSScriptRoot 'Updater.Core.psm1') -Force -DisableNameChecking
if ($env:OS -ne 'Windows_NT' -or $PSVersionTable.PSVersion -lt [version]'5.1') { throw 'Requires PowerShell 5.1+ on Windows.' }
if ($ReadManifest) {
    Assert-UpdateUrl $ManifestUrl $null $false
    $temporaryManifest = Join-Path ([IO.Path]::GetTempPath()) ('FOSD-manifest-' + [guid]::NewGuid().ToString('N'))
    try {
        Receive-UpdateFile $ManifestUrl $temporaryManifest 1MB 30 (Test-GitHubReleaseUrl $ManifestUrl)
        # ASCII keeps the original UTF-8 JSON intact through Windows PowerShell's stdout.
        [Console]::WriteLine([Convert]::ToBase64String([IO.File]::ReadAllBytes($temporaryManifest)))
    }
    finally {
        if (Test-Path -LiteralPath $temporaryManifest) { [IO.File]::Delete($temporaryManifest) }
    }
    return
}
Assert-RelativePath $Executable
if ($Executable -match '[/\\]' -or -not $Executable.EndsWith('.exe', [StringComparison]::OrdinalIgnoreCase)) { throw 'Executable must be a root-level .exe filename.' }
$installPath = [IO.Path]::GetFullPath($InstallDir).TrimEnd('\')
if ($installPath -eq [IO.Path]::GetPathRoot($installPath).TrimEnd('\') -or
    -not (Test-Path -LiteralPath $installPath -PathType Container)) { throw 'Choose an existing application directory, not a drive root.' }
Assert-PlainPath $installPath
if ($PSScriptRoot.Equals($installPath, [StringComparison]::OrdinalIgnoreCase) -or
    $PSScriptRoot.StartsWith($installPath + '\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Run Updater outside the target installation directory.' }
$targetExecutable = Join-SafePath $installPath $Executable
if (-not (Test-Path -LiteralPath $targetExecutable -PathType Leaf)) { throw "Target executable not found: $targetExecutable" }
$statePath = $installPath + '.updater'
Assert-PlainPath $statePath
New-Item -ItemType Directory -Path $statePath -Force | Out-Null
$lock = $null
$transaction = $null
$pendingPath = Join-Path $statePath 'pending.json'
try {
    $lockPath = Join-Path $statePath 'update.lock'
    Assert-PlainPath $lockPath
    $lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    if ($Recover) {
        if (-not (Test-Path -LiteralPath $pendingPath)) { throw 'No pending transaction to recover.' }
        Stop-TargetApplication $targetExecutable $GracefulCloseSeconds ([bool]$ForceStop)
        Restore-UpdateTransaction $installPath $statePath
        [pscustomobject]@{ Status = 'Recovered'; InstallDir = $installPath }
        return
    }
    if (Test-Path -LiteralPath $pendingPath) { throw 'Interrupted update: run -InstallDir <path> -Recover first.' }
    Assert-UpdateUrl $ManifestUrl $null ([bool]$AllowInsecureHttp)
    $isGitHubManifest = Test-GitHubReleaseUrl $ManifestUrl
    $transactionName = 'transaction-' + [guid]::NewGuid().ToString('N')
    $transaction = Join-Path $statePath $transactionName
    New-Item -ItemType Directory -Path $transaction | Out-Null
    $manifestPath = Join-Path $transaction 'manifest.json'
    Receive-UpdateFile $ManifestUrl $manifestPath 1MB 30 (Test-GitHubReleaseUrl $ManifestUrl)
    $manifest = Get-Content -LiteralPath $manifestPath -Raw -Encoding UTF8 | ConvertFrom-Json
    foreach ($key in @('schemaVersion', 'product', 'version', 'packageUrl', 'sha256', 'executable')) {
        if (-not $manifest.PSObject.Properties[$key]) { throw "Missing manifest field: $key" }
    }
    if ($manifest.schemaVersion -ne 1 -or $manifest.product -cne $Product -or
        $manifest.executable -ine $Executable -or $manifest.version -notmatch '^\d+\.\d+\.\d+(?:[-+][A-Za-z0-9.-]+)?$' -or
        $manifest.sha256 -notmatch '^[A-Fa-f0-9]{64}$' -or [string]::IsNullOrWhiteSpace($manifest.packageUrl)) {
        throw 'Invalid manifest: schema/product/executable/version/hash mismatch.'
    }
    if (($ExpectedVersion -and -not $ExpectedSha256) -or ($ExpectedSha256 -and -not $ExpectedVersion)) {
        throw 'ExpectedVersion and ExpectedSha256 must be supplied together.'
    }
    if ($ExpectedVersion -and ($manifest.version -cne $ExpectedVersion -or
        $manifest.sha256 -ine $ExpectedSha256)) {
        throw 'The published release changed after the update check. Check again before installing.'
    }
    $packageUrl = [uri]::new($ManifestUrl, [string]$manifest.packageUrl)
    $isGitHubRelease = Test-GitHubReleasePair $ManifestUrl $packageUrl
    if ($isGitHubManifest -and -not $isGitHubRelease) {
        throw 'GitHub release packages must use an attachment path from the same repository.'
    }
    Assert-UpdateUrl $packageUrl $ManifestUrl ([bool]$AllowInsecureHttp) $isGitHubRelease
    $archivePath = Join-Path $transaction 'package.zip'
    Receive-UpdateFile $packageUrl $archivePath 1GB 600 $isGitHubRelease
    if ((Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash -ne $manifest.sha256) { throw 'Package SHA-256 mismatch.' }
    $payload = Expand-UpdateArchive $archivePath (Join-Path $transaction 'extract') $Executable
    $entries = @()
    $bundledModels = @(Get-BundledModelPaths)
    foreach ($file in @(Get-ChildItem -LiteralPath $payload -File -Recurse -Force | Sort-Object FullName)) {
        $relative = $file.FullName.Substring($payload.TrimEnd('\').Length + 1).Replace('\', '/')
        # Install missing preset models without replacing local meshes or calibration.
        if ($relative -ieq 'config/parameters.ini' -or
            ($relative -imatch '^data(?:/|$)' -and $relative -notin $bundledModels)) { continue }
        $target = Join-SafePath $installPath $relative
        if ($relative -in $bundledModels -and (Test-Path -LiteralPath $target -PathType Leaf)) { continue }
        if (Test-Path -LiteralPath $target -PathType Container) { throw "File/directory conflict: $relative" }
        $entries += [pscustomobject]@{
            path = $relative; existed = (Test-Path -LiteralPath $target -PathType Leaf)
            originalHash = $null; newHash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
        }
    }
    if ($CheckOnly) {
        [pscustomobject]@{ Status = 'Checked'; Version = $manifest.version; Files = $entries.Count; InstallDir = $installPath }
        Assert-PlainPath $transaction
        Remove-Item -LiteralPath $transaction -Recurse -Force
        return
    }
    Stop-TargetApplication $targetExecutable $GracefulCloseSeconds ([bool]$ForceStop)
    $backupRoot = Join-Path $transaction 'backup'
    foreach ($entry in $entries) {
        $target = Join-SafePath $installPath $entry.path
        if ($entry.existed) {
            $backup = Join-SafePath $backupRoot $entry.path
            New-Item -ItemType Directory -Path (Split-Path -Parent $backup) -Force | Out-Null
            Copy-Item -LiteralPath $target -Destination $backup -ErrorAction Stop
            $entry.originalHash = (Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash
        }
    }
    # Persist the complete rollback plan before touching any installed file.
    Write-UpdateJson $pendingPath @{ installPath = $installPath; transaction = $transactionName; entries = $entries }
    try {
        foreach ($entry in $entries) {
            $target = Join-SafePath $installPath $entry.path
            New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force | Out-Null
            Copy-Item -LiteralPath (Join-SafePath $payload $entry.path) -Destination $target -Force -ErrorAction Stop
            if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne
                (Get-FileHash -LiteralPath (Join-SafePath $payload $entry.path) -Algorithm SHA256).Hash) { throw "Installed hash mismatch: $($entry.path)" }
        }
        Write-UpdateJson (Join-Path $transaction 'result.json') @{
            product = $Product; version = $manifest.version; sha256 = $manifest.sha256; installedAt = [DateTime]::UtcNow.ToString('o')
        }
        Remove-Item -LiteralPath $pendingPath -Force
    }
    catch {
        $originalFailure = $_
        try { Restore-UpdateTransaction $installPath $statePath }
        catch { throw "Update failed: $originalFailure. $_. Backups retained in $transaction" }
        throw "Update failed and was rolled back: $originalFailure"
    }
    try {
        Write-UpdateJson (Join-Path $statePath 'installed.json') @{
            product = $Product; version = $manifest.version; sha256 = $manifest.sha256; installedAt = [DateTime]::UtcNow.ToString('o')
        }
    }
    catch { Write-Warning "Files were installed successfully, but installed.json could not be updated: $_" }
    [pscustomobject]@{ Status = 'Installed'; Version = $manifest.version; Files = $entries.Count; BackupDir = $backupRoot; InstallDir = $installPath }
    # Launch failure is separate from file installation.
    if ($StartAfterUpdate) { Start-Process -FilePath $targetExecutable -WorkingDirectory $installPath }
}
finally {
    if ($lock) { $lock.Dispose() }
    if ($transaction -and (Test-Path -LiteralPath $transaction) -and -not (Test-Path -LiteralPath $pendingPath)) {
        Assert-PlainPath $transaction
        if (Test-Path -LiteralPath (Join-Path $transaction 'result.json')) {
            foreach ($staging in @('package.zip', 'manifest.json', 'extract')) {
                $stagingPath = Join-Path $transaction $staging
                if (Test-Path -LiteralPath $stagingPath) { Remove-Item -LiteralPath $stagingPath -Recurse -Force }
            }
        }
        else { Remove-Item -LiteralPath $transaction -Recurse -Force }
    }
}
