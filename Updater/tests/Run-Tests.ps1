[CmdletBinding()]
param([string]$ResultsDir)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$updater = Split-Path -Parent $PSScriptRoot
Import-Module (Join-Path $updater 'Updater.Core.psm1') -Force -DisableNameChecking
Add-Type -AssemblyName System.IO.Compression.FileSystem
if (-not $ResultsDir) { $ResultsDir = Join-Path ([IO.Path]::GetTempPath()) ('FOSD-Updater-tests-' + [guid]::NewGuid().ToString('N')) }
$testRoot = [IO.Path]::GetFullPath($ResultsDir)
if (Test-Path -LiteralPath $testRoot) { throw 'Use a new, empty test result directory.' }
New-Item -ItemType Directory -Path $testRoot | Out-Null
$results = [Collections.Generic.List[object]]::new()
$held = $null
$child = $null
$outside = $null
$executable = 'UpdaterFixture.exe'
$product = 'Updater-Fixture'
$clientScript = Join-Path $updater 'UpdateClient.ps1'
$publishScript = Join-Path $updater 'Publish-GitHubRelease.ps1'
$packScript = Join-Path $updater 'Pack-Release.ps1'
$repository = Join-Path $testRoot 'repository'
$install = Join-Path $testRoot 'install'
$manifestUrl = [uri]'https://github.com/FOSD-Test/Fixture/releases/latest/download/manifest.json'
$packageUrl = 'https://github.com/FOSD-Test/Fixture/releases/download/V3.0.1/package.zip'

function Assert-True([bool]$Value, [string]$Message) { if (-not $Value) { throw $Message } }
function Put([string]$Path, [string]$Text) {
    New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
    [IO.File]::WriteAllText($Path, $Text)
}
function Read([string]$Path) { return [IO.File]::ReadAllText($Path) }
function Expect-Failure([scriptblock]$Action, [string]$Pattern) {
    $failed = $false
    try { & $Action | Out-Null }
    catch {
        $failed = $true
        if ($_.ToString() -notmatch $Pattern) { throw "Unexpected failure (wanted $Pattern): $_" }
    }
    if (-not $failed) { throw 'Expected failure, but operation succeeded.' }
}
function Case([string]$Name, [scriptblock]$Action) {
    try {
        & $Action
        $results.Add([pscustomobject]@{ name = $Name; passed = $true })
        Write-Host "PASS $Name"
    }
    catch {
        $results.Add([pscustomobject]@{ name = $Name; passed = $false; error = $_.ToString() })
        throw
    }
}
function Client([switch]$Check, [switch]$Force, [switch]$Launch) {
    & $fixtureClient -ManifestUrl $manifestUrl -InstallDir $install -Product $product -Executable $executable `
        -CheckOnly:$Check -ForceStop:$Force -StartAfterUpdate:$Launch -GracefulCloseSeconds 1
}
function New-Zip([string]$Path, [hashtable]$Files) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::Open($Path, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $Files.Keys) {
            $entry = $zip.CreateEntry($name)
            $writer = [IO.StreamWriter]::new($entry.Open())
            try { $writer.Write($Files[$name]) } finally { $writer.Dispose() }
        }
    }
    finally { $zip.Dispose() }
}

try {
    Case 'PowerShell syntax of all scripts' {
        foreach ($file in Get-ChildItem -LiteralPath $updater -Recurse -File | Where-Object { $_.Extension -in @('.ps1', '.psm1') }) {
            $tokens = $null; $errors = $null
            $null = [Management.Automation.Language.Parser]::ParseFile($file.FullName, [ref]$tokens, [ref]$errors)
            Assert-True ($errors.Count -eq 0) ($errors -join '; ')
        }
    }
    Case 'GitHub release URLs and redirect hosts are tightly validated' {
        $githubManifest = [uri]'https://github.com/Swimers/FOSD/releases/latest/download/manifest.json'
        $githubPackage = [uri]'https://github.com/Swimers/FOSD/releases/download/v3.0.2/FOSD-Classic-QWidgets-3.0.2-win64.zip'
        $otherRepository = [uri]'https://github.com/Other/FOSD/releases/download/v3.0.2/package.zip'
        $assetHost = [uri]'https://release-assets.githubusercontent.com/release/object?token=signed'
        Assert-True (Test-GitHubReleaseUrl $githubManifest) 'Canonical latest manifest URL was rejected.'
        Assert-True (Test-GitHubReleaseUrl $githubPackage) 'Versioned GitHub package URL was rejected.'
        Assert-True (Test-GitHubReleasePair $githubManifest $githubPackage) 'Same-repository release pair was rejected.'
        Assert-True (-not (Test-GitHubReleasePair $githubManifest $otherRepository)) 'Cross-repository package was accepted.'
        Assert-True (Test-GitHubRedirectTarget $githubManifest $assetHost) 'Official GitHub asset host was rejected.'
        Assert-True (Test-GitHubRedirectTarget $githubManifest ([uri]'https://github.com/Swimers/FOSD/releases/download/v3.0.2/manifest.json')) 'Latest manifest alias redirect was rejected.'
        Assert-True (-not (Test-GitHubRedirectTarget $githubPackage ([uri]'https://github.com/Swimers/FOSD/releases/download/v3.0.3/other.zip'))) 'GitHub redirect to a different release asset was accepted.'
        Assert-True (-not (Test-GitHubRedirectTarget $githubManifest ([uri]'https://downloads.example.com/package.zip'))) 'Unknown redirect host was accepted.'
        Assert-True (-not (Test-GitHubRedirectTarget $githubManifest ([uri]'http://release-assets.githubusercontent.com/package.zip'))) 'HTTPS downgrade was accepted.'
        Assert-True (-not (Test-GitHubRedirectTarget $githubManifest ([uri]'https://release-assets.githubusercontent.com:444/package.zip'))) 'Nonstandard redirect port was accepted.'
        Assert-True (-not (Test-GitHubRedirectTarget ([uri]'https://updates.example.com/manifest.json') $assetHost)) 'Non-GitHub source was allowed to redirect off-host.'
        foreach ($invalid in @('http://github.com/Swimers/FOSD/releases/latest/download/manifest.json',
            'https://updates.example.com/manifest.json', $githubPackage)) {
            Expect-Failure { Assert-UpdateManifestUrl ([uri]$invalid) } 'GitHub Release HTTPS'
        }
    }
    Case 'Package a clean release ZIP and feed it to publisher' {
        $deploy = Join-Path $testRoot 'pack-source'
        $packOutput = Join-Path $testRoot 'pack-output'
        $models = Join-Path $testRoot 'pack-models'
        foreach ($modelPath in Get-BundledModelPaths) { Put (Join-Path $models (Split-Path -Leaf $modelPath)) 'default model' }
        [IO.File]::WriteAllBytes((Join-Path $testRoot 'fixture-copy.exe'), [byte[]]@(1, 2, 3, 4))
        foreach ($runtime in @(
            'Qt5Core.dll', 'Qt5Gui.dll', 'Qt5Widgets.dll', 'Qt5Network.dll', 'Qt5SerialPort.dll',
            'lib/Qt5Sql.dll', 'platforms/qwindows.dll', 'lib/plugins/sqldrivers/qsqlite.dll', 'vtkCommonCore-8.2.dll',
            'lib/FOSD-Classic-Application.dll', 'CustomRuntime.dll', 'vendor/extra.dll',
            'config/core-defaults.ini', 'config/parameters.ini', 'config/private.ini', 'data/QSS/theme.qss',
            'data/QSS/LICENSE', 'data/model/private.stl', 'data/model/imu_flat_plate_900x600mm.stl', 'data/capture.csv', 'logs/runtime.log',
            'debug.pdb', 'Qt5Cored.dll', 'QVTKWidgetPlugind.dll', 'vtkCommonCore-8.2d.dll', 'test_runner.exe', 'qt.conf', 'LICENSE'
        )) { Put (Join-Path $deploy $runtime) ("fixture: $runtime") }
        Copy-Item -LiteralPath (Join-Path $updater '../apps/FOSD-Classic-QWidgets/qt.conf') -Destination $deploy
        Copy-Item -LiteralPath (Join-Path $testRoot 'fixture-copy.exe') -Destination (Join-Path $deploy $executable)
        $result = & $packScript -SourceDir $deploy -Version '3.0.1' -OutputDirectory $packOutput `
            -Product $product -Executable $executable -Label 'fixture' -ModelSourceDir $models
        Assert-True (Test-Path -LiteralPath $result.Archive) 'ZIP was not created.'
        Assert-True (Test-Path -LiteralPath ($result.Archive + '.sha256')) 'ZIP checksum sidecar was not created.'
        Assert-True ((Get-FileHash -LiteralPath $result.Archive -Algorithm SHA256).Hash -eq $result.SHA256) 'Returned ZIP hash is wrong.'
        $zip = [IO.Compression.ZipFile]::OpenRead($result.Archive)
        try {
            $names = @($zip.Entries | ForEach-Object { $_.FullName.Replace('\', '/') })
            foreach ($required in @("$product-3.0.1-win64-fixture-", "/$executable", '/config/core-defaults.ini', '/data/QSS/theme.qss', '/data/QSS/LICENSE', '/BUILD-INFO.json', '/SHA256SUMS.txt', '/Updater/UpdateClient.ps1', '/Updater/Updater.Core.psm1')) {
                Assert-True ([bool]($names | Where-Object { $_.Contains($required) })) "Expected packaged path missing: $required"
            }
            foreach ($modelPath in Get-BundledModelPaths) {
                Assert-True ([bool]($names | Where-Object { $_.EndsWith("/$modelPath") })) "Bundled model missing from ZIP: $modelPath"
            }
            $dlls = @($names | Where-Object { $_ -match '\.dll$' })
            Assert-True (-not [bool]($dlls | Where-Object { $_ -notmatch '^[^/]+/lib/' })) 'DLL found outside lib/.'
            foreach ($relative in @('lib/Qt5Core.dll', 'lib/vtkCommonCore-8.2.dll', 'lib/CustomRuntime.dll',
                'lib/extra.dll', 'lib/plugins/platforms/qwindows.dll', 'lib/plugins/sqldrivers/qsqlite.dll')) {
                Assert-True ([bool]($names | Where-Object { $_.EndsWith("/$relative") })) "DLL missing: $relative"
            }
            foreach ($forbidden in @('parameters.ini', 'private.ini', 'private.stl', 'imu_flat_plate_900x600mm.stl', 'capture.csv', 'runtime.log', 'debug.pdb', 'Qt5Cored.dll', 'QVTKWidgetPlugind.dll', 'vtkCommonCore-8.2d.dll', 'test_runner.exe')) {
                Assert-True (-not [bool]($names | Where-Object { $_.EndsWith($forbidden, [StringComparison]::OrdinalIgnoreCase) })) "Private/build file leaked into package: $forbidden"
            }
        }
        finally { $zip.Dispose() }
        $packageRepo = Join-Path $testRoot 'pack-repository'
        $prepared = & $publishScript -PackagePath $result.Archive -Version '3.0.1' -PrepareDirectory $packageRepo `
            -Tag 'V3.0.1' -Product $product -Executable $executable -ReleaseNotes 'Fixture update notes'
        $manifest = Read (Join-Path $packageRepo 'manifest.json') | ConvertFrom-Json
        Assert-True ($manifest.releaseNotes -eq 'Fixture update notes') 'Publisher did not persist update notes.'
        Assert-True ($manifest.packageUrl.EndsWith("/V3.0.1/$product-3.0.1-win64.zip")) 'Explicit tag was not used in the package URL.'
        Assert-True ($prepared.SHA256 -eq $manifest.sha256 -and $manifest.sha256 -eq $result.SHA256) 'Prepared package hash is wrong.'
        Assert-True ($prepared.Assets.Count -eq 3) 'Unexpected number of prepared release assets.'
        Expect-Failure {
            & $publishScript -PackagePath $result.Archive -Version '3.0.2' -Product $product -Executable $executable `
                -PrepareDirectory (Join-Path $testRoot 'wrong-version-assets')
        } 'package metadata does not match'
        Expect-Failure { & $packScript -SourceDir $deploy -Version '3.0.1' -OutputDirectory $packOutput `
            -Product $product -Executable $executable -Label 'missing-model' -ModelSourceDir (Join-Path $testRoot 'missing-models') } 'Required default model is missing'
        Put (Join-Path $deploy 'lib/CustomRuntime.dll') 'conflicting DLL'
        Expect-Failure { & $packScript -SourceDir $deploy -Version '3.0.1' -OutputDirectory $packOutput `
            -Product $product -Executable $executable -Label 'duplicate' -ModelSourceDir $models } 'Multiple deployment files map'
    }
    Case 'Incomplete deployment is rejected without output' {
        $incomplete = Join-Path $testRoot 'pack-incomplete'
        Put (Join-Path $incomplete $executable) 'fixture'
        $out = Join-Path $testRoot 'pack-incomplete-output'
        Expect-Failure { & $packScript -SourceDir $incomplete -Version '3.0.1' -OutputDirectory $out -Product $product -Executable $executable } 'required runtime file is missing'
        Assert-True (-not (Get-ChildItem -LiteralPath $out -File -ErrorAction SilentlyContinue)) 'Incomplete deployment produced an archive.'
    }
    New-Item -ItemType Directory -Path $install | Out-Null
    $compiler = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
    $source = Join-Path $testRoot 'fixture.cs'
    Put $source 'class Fixture { static void Main(string[] args) { if(args.Length > 0) { System.Threading.Thread.Sleep(120000); } else { System.IO.File.WriteAllText("started.txt", "started"); } } }'
    & $compiler /nologo /target:exe ("/out:" + (Join-Path $install $executable)) $source
    if ($LASTEXITCODE -ne 0) { throw 'Fixture compilation failed.' }
    $exeBytes = [IO.File]::ReadAllBytes((Join-Path $install $executable))
    $payload = Join-Path $testRoot 'payload\version-wrapper'
    Put (Join-Path $payload 'config/parameters.ini') 'PUBLISHER PRIVATE CONFIG'
    Put (Join-Path $payload 'config/core-defaults.ini') 'new-defaults'
    Put (Join-Path $payload 'data/model.stl') 'PUBLISHER PRIVATE MODEL'
    Put (Join-Path $payload 'data/Model/LeftWing2_new.stl') 'bundled-wing'
    Put (Join-Path $payload 'data/Model/imu_flat_reference_800x400mm.stl') 'bundled-imu'
    Put (Join-Path $payload 'Qt5Core.dll') 'new-dll'
    Put (Join-Path $payload 'plugins/plugin.dll') 'new-plugin'
    Put (Join-Path $payload 'z-locked.dll') 'new-locked'
    [IO.File]::WriteAllBytes((Join-Path $payload $executable), $exeBytes)
    Put (Join-Path $install 'config/parameters.ini') 'local-config'
    Put (Join-Path $install 'config/core-defaults.ini') 'old-defaults'
    Put (Join-Path $install 'data/model.stl') 'local-model'
    Put (Join-Path $install 'data/Model/LeftWing2_new.stl') 'local-wing'
    Put (Join-Path $install 'Qt5Core.dll') 'old-dll'
    Put (Join-Path $install 'obsolete.dll') 'keep-old-unmanaged'
    Put (Join-Path $install 'z-locked.dll') 'old-locked'
    New-Item -ItemType Directory -Path $repository | Out-Null
    $package = Join-Path $repository 'package.zip'
    [IO.Compression.ZipFile]::CreateFromDirectory((Split-Path -Parent $payload), $package)
    $manifestPath = Join-Path $repository 'manifest.json'
    Write-UpdateJson $manifestPath @{
        schemaVersion = 1; version = '3.0.1'; product = $product; executable = $executable
        packageUrl = $packageUrl; sha256 = (Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash
    }
    $savedManifest = Read $manifestPath
    # Replace only HTTP transport in a disposable copy. Production URL validation
    # and download/install logic still run; no local server or external service is needed.
    $fixtureDir = Join-Path $testRoot 'fixture-updater'
    New-Item -ItemType Directory -Path $fixtureDir | Out-Null
    Copy-Item -LiteralPath $clientScript -Destination $fixtureDir
    $fixtureClient = Join-Path $fixtureDir 'UpdateClient.ps1'
    $core = Read (Join-Path $updater 'Updater.Core.psm1')
    $transport = @'
function Receive-UpdateFile([uri]$Url, [string]$Destination, [long]$MaxBytes, [int]$TimeoutSeconds) {
    $fixture = switch ($Url.AbsoluteUri) {
        'https://github.com/FOSD-Test/Fixture/releases/latest/download/manifest.json' { 'manifest.json' }
        'https://github.com/FOSD-Test/Fixture/releases/download/V3.0.1/package.zip' { 'package.zip' }
        default { throw "Unexpected test download URL: $Url" }
    }
    $source = Join-Path (Split-Path -Parent $PSScriptRoot) ('repository/' + $fixture)
    Copy-Item -LiteralPath $source -Destination $Destination
}
Export-ModuleMember -Function Receive-UpdateFile
'@
    Put (Join-Path $fixtureDir 'Updater.Core.psm1') ($core + "`r`n" + $transport)
    Case 'Reject local sources before downloading' {
        Expect-Failure { & $clientScript -ReadManifest -ManifestUrl 'http://127.0.0.1/manifest.json' } 'GitHub Release HTTPS'
        Expect-Failure { & $clientScript -ManifestUrl 'https://host.example/manifest.json' -InstallDir $install -Executable $executable -Product $product } 'GitHub Release HTTPS'
    }
    Case 'Download and check without changing installation' {
        $result = Client -Check
        Assert-True ($result.Status -eq 'Checked') 'Check status missing.'
        Assert-True ((Read (Join-Path $install 'Qt5Core.dll')) -eq 'old-dll') 'Check modified files.'
    }
    Case 'Expected release details reject a changed manifest' {
        $expectedHash = ($savedManifest | ConvertFrom-Json).sha256
        Expect-Failure {
            & $fixtureClient -ManifestUrl $manifestUrl -InstallDir $install -Product $product -Executable $executable `
                -CheckOnly -ExpectedVersion '3.0.0' -ExpectedSha256 $expectedHash
        } 'release changed after the update check'
    }
    Case 'Hash mismatch rejected before application changes' {
        $bad = $savedManifest | ConvertFrom-Json; $bad.sha256 = '0' * 64
        Write-UpdateJson (Join-Path $repository 'manifest.json') $bad
        Expect-Failure { Client } 'SHA-256 mismatch'
        Assert-True ((Read (Join-Path $install 'Qt5Core.dll')) -eq 'old-dll') 'Hash mismatch changed files.'
        Put (Join-Path $repository 'manifest.json') $savedManifest
    }
    Case 'Cross-origin package and executable mismatch rejected' {
        $bad = $savedManifest | ConvertFrom-Json; $bad.packageUrl = 'https://github.com/Other/Fixture/releases/download/V3.0.1/package.zip'
        Write-UpdateJson (Join-Path $repository 'manifest.json') $bad
        Expect-Failure { Client } 'same repository'
        $bad = $savedManifest | ConvertFrom-Json; $bad.executable = 'other.exe'
        Write-UpdateJson (Join-Path $repository 'manifest.json') $bad
        Expect-Failure { Client } 'mismatch'
        Put (Join-Path $repository 'manifest.json') $savedManifest
    }
    Case 'Unsafe ZIP entries and case collisions rejected' {
        foreach ($entry in @('../escape.txt', 'C:/escape.txt', 'foo:stream', 'CON.txt', 'folder/file.')) {
            $badZip = Join-Path $testRoot ([guid]::NewGuid().ToString('N') + '.zip')
            New-Zip $badZip @{ $entry = 'bad' }
            Expect-Failure { Expand-UpdateArchive $badZip (Join-Path $testRoot 'bad-extract') $executable } 'Invalid'
        }
        $badZip = Join-Path $testRoot 'duplicate.zip'
        $zip = [IO.Compression.ZipFile]::Open($badZip, [IO.Compression.ZipArchiveMode]::Create)
        try { $null = $zip.CreateEntry('A.dll'); $null = $zip.CreateEntry('a.DLL') }
        finally { $zip.Dispose() }
        Expect-Failure { Expand-UpdateArchive $badZip (Join-Path $testRoot 'bad-extract') $executable } 'Duplicate'
    }
    Case 'Installation junction cannot escape target' {
        $external = Join-Path $testRoot 'external'; New-Item -ItemType Directory -Path $external | Out-Null
        $junction = Join-Path $install 'plugins'
        New-Item -ItemType Junction -Path $junction -Target $external | Out-Null
        try {
            Expect-Failure { Client } 'Reparse'
            Assert-True (-not (Test-Path -LiteralPath (Join-Path $external 'plugin.dll'))) 'Wrote outside installation.'
        }
        finally { [IO.Directory]::Delete($junction) }
    }
    Case 'Concurrent updater lock rejected' {
        $held = [IO.File]::Open(($install + '.updater\update.lock'), 'Open', 'ReadWrite', 'None')
        try { Expect-Failure { Client } 'used by another process|sharing|because it is being used' }
        finally { $held.Dispose(); $held = $null }
    }
    Case 'Locked destination triggers restoration of earlier files' {
        $held = [IO.File]::Open((Join-Path $install 'z-locked.dll'), 'Open', 'Read', 'Read')
        try { Expect-Failure { Client } 'rolled back' }
        finally { $held.Dispose(); $held = $null }
        Assert-True ((Read (Join-Path $install 'Qt5Core.dll')) -eq 'old-dll') 'DLL not restored.'
        Assert-True ((Read (Join-Path $install 'config/core-defaults.ini')) -eq 'old-defaults') 'Defaults not restored.'
        Assert-True (-not (Test-Path -LiteralPath (Join-Path $install 'plugins/plugin.dll'))) 'New file not removed.'
        Assert-True (-not (Test-Path -LiteralPath ($install + '.updater\pending.json'))) 'Successful rollback left pending state.'
    }
    Case 'Interrupted update blocks install and supports explicit recovery' {
        $state = $install + '.updater'; $tx = 'transaction-interrupted'
        $backup = Join-Path $state ($tx + '\backup\Qt5Core.dll')
        Put $backup 'old-dll'
        Put (Join-Path $install 'Qt5Core.dll') 'partially-written'
        Put (Join-Path $install 'unexpected-new.dll') 'do-not-delete-user-data'
        Write-UpdateJson (Join-Path $state 'pending.json') @{
            installPath = $install; transaction = $tx
            entries = @(
                @{ path = 'Qt5Core.dll'; existed = $true; originalHash = (Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash; newHash = '0' * 64 },
                @{ path = 'unexpected-new.dll'; existed = $false; originalHash = $null; newHash = (Get-FileHash -InputStream ([IO.MemoryStream]::new([Text.Encoding]::UTF8.GetBytes('expected-new-version'))) -Algorithm SHA256).Hash }
            )
        }
        Expect-Failure { Client } 'Interrupted update'
        Expect-Failure { & $clientScript -InstallDir $install -Executable $executable -Recover } 'Unexpected file appeared'
        Assert-True ((Read (Join-Path $install 'unexpected-new.dll')) -eq 'do-not-delete-user-data') 'Recovery overwrote unrelated data.'
        Put (Join-Path $install 'unexpected-new.dll') 'expected-new-version'
        $result = & $clientScript -InstallDir $install -Executable $executable -Recover
        Assert-True ($result.Status -eq 'Recovered') 'Recovery failed.'
        Assert-True ((Read (Join-Path $install 'Qt5Core.dll')) -eq 'old-dll') 'Recovery did not restore bytes.'
        Assert-True (-not (Test-Path -LiteralPath (Join-Path $install 'unexpected-new.dll'))) 'Recovery did not remove its own interrupted file.'
    }
    Case 'Running target rejected by default; same-name other install untouched' {
        $otherInstall = Join-Path $testRoot 'other-install'; New-Item -ItemType Directory -Path $otherInstall | Out-Null
        $otherExe = Join-Path $otherInstall $executable
        [IO.File]::WriteAllBytes($otherExe, $exeBytes)
        $script:outside = Start-Process -FilePath $otherExe -ArgumentList 'sleep' -WindowStyle Hidden -PassThru
        $script:child = Start-Process -FilePath (Join-Path $install $executable) -ArgumentList 'sleep' -WindowStyle Hidden -PassThru
        Expect-Failure { Client } 'Target application is running'
        Assert-True (-not $script:outside.HasExited) 'Other installation was closed.'
    }
    Case 'Force stop, overwrite, preserve local data, launch and retain backup' {
        $result = Client -Force -Launch
        Assert-True ($result.Status -eq 'Installed') 'No installed result.'
        Assert-True ($script:child.WaitForExit(5000)) 'Target process not stopped.'
        Assert-True (-not $script:outside.HasExited) 'Other installation was closed.'
        Assert-True ((Read (Join-Path $install 'Qt5Core.dll')) -eq 'new-dll') 'DLL not updated.'
        Assert-True ((Read (Join-Path $install 'plugins/plugin.dll')) -eq 'new-plugin') 'New plugin missing.'
        Assert-True ((Read (Join-Path $install 'config/parameters.ini')) -eq 'local-config') 'Local parameters overwritten.'
        Assert-True ((Read (Join-Path $install 'data/model.stl')) -eq 'local-model') 'Local model overwritten.'
        Assert-True ((Read (Join-Path $install 'data/Model/LeftWing2_new.stl')) -eq 'local-wing') 'Existing default model overwritten.'
        Assert-True ((Read (Join-Path $install 'data/Model/imu_flat_reference_800x400mm.stl')) -eq 'bundled-imu') 'Missing default model not installed.'
        Assert-True ((Read (Join-Path $install 'config/core-defaults.ini')) -eq 'new-defaults') 'Defaults did not update.'
        Assert-True ((Read (Join-Path $install 'obsolete.dll')) -eq 'keep-old-unmanaged') 'Unmanaged file deleted.'
        Assert-True ((Read (Join-Path $result.BackupDir 'Qt5Core.dll')) -eq 'old-dll') 'Backup missing.'
        $installed = Get-Content -LiteralPath (Join-Path ($install + '.updater') 'installed.json') -Raw | ConvertFrom-Json
        Assert-True ($installed.version -eq '3.0.1') 'Installed version record missing.'
        $transaction = Split-Path -Parent $result.BackupDir
        Assert-True (-not (Test-Path -LiteralPath (Join-Path $transaction 'package.zip'))) 'Staged archive was not cleaned.'
        for ($i = 0; $i -lt 30 -and -not (Test-Path -LiteralPath (Join-Path $install 'started.txt')); $i++) { Start-Sleep -Milliseconds 100 }
        Assert-True (Test-Path -LiteralPath (Join-Path $install 'started.txt')) 'Application did not launch in install directory.'
    }
    Case 'Reapply the same release' { Assert-True ((Client).Status -eq 'Installed') 'Reapply failed.' }
}
finally {
    if ($held) { $held.Dispose() }
    foreach ($process in @($script:child, $script:outside)) {
        if ($process -and -not $process.HasExited) { $process.Kill(); $null = $process.WaitForExit(5000) }
    }
    $report = @{ PowerShell = $PSVersionTable.PSVersion.ToString(); results = @($results.ToArray()); recordedAt = [DateTime]::UtcNow.ToString('o') }
    Write-UpdateJson (Join-Path $testRoot 'results.json') $report
    Write-Host "Results: $testRoot"
}
