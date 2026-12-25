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
$server = $null
$held = $null
$child = $null
$outside = $null
$executable = 'UpdaterFixture.exe'
$product = 'Updater-Fixture'
$clientScript = Join-Path $updater 'UpdateClient.ps1'
$publishScript = Join-Path $updater 'Publish-Update.ps1'
$packScript = Join-Path $updater 'Pack-Release.ps1'
$repository = Join-Path $testRoot 'repository'
$install = Join-Path $testRoot 'install'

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
    & $clientScript -ManifestUrl $manifestUrl -InstallDir $install -Product $product -Executable $executable `
        -AllowInsecureHttp -CheckOnly:$Check -ForceStop:$Force -StartAfterUpdate:$Launch -GracefulCloseSeconds 1
}
function Publish([string]$Archive) {
    & $publishScript -PackagePath $Archive -Version '3.0.1' -Repository $repository -Product $product -Executable $executable | Out-Null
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
        Assert-True (-not (Test-GitHubRedirectTarget ([uri]'https://updates.example.com/manifest.json') $assetHost)) 'LAN source was allowed to redirect off-host.'
    }
    Case 'Package a clean release ZIP and feed it to publisher' {
        $deploy = Join-Path $testRoot 'pack-source'
        $packOutput = Join-Path $testRoot 'pack-output'
        [IO.File]::WriteAllBytes((Join-Path $testRoot 'fixture-copy.exe'), [byte[]]@(1, 2, 3, 4))
        foreach ($runtime in @(
            'lib/FOSD-Classic-Application.dll', 'extra/msvcp140.dll', 'vcruntime140.dll',
            'Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6Network.dll', 'Qt6SerialPort.dll',
            'Qt6Sql.dll', 'platforms/qwindows.dll', 'sqldrivers/qsqlite.dll', 'vtkCommonCore-9.7.dll',
            'config/core-defaults.ini', 'config/parameters.ini', 'config/private.ini', 'data/QSS/theme.qss',
            'data/QSS/LICENSE', 'data/model/private.stl', 'data/capture.csv', 'logs/runtime.log',
            'debug.pdb', 'Qt6Cored.dll', 'QVTKWidgetPlugind.dll', 'vtkCommonCore-9.7d.dll', 'test_runner.exe', 'qt.conf', 'LICENSE'
        )) { Put (Join-Path $deploy $runtime) ("fixture: $runtime") }
        Copy-Item -LiteralPath (Join-Path $testRoot 'fixture-copy.exe') -Destination (Join-Path $deploy $executable)
        $models = Join-Path $testRoot 'models'
        foreach ($path in Get-BundledModelPaths) { Put (Join-Path $models (Split-Path -Leaf $path)) 'fixture' }
        Put (Join-Path $models 'YZX5.json') '{"version":1,"sensorPos":[1,2,3,4,5],"sectionX":[],"beta":[],"bounds":[[],[]],"referenceNm":[1550],"private":"secret"}'
        Put (Join-Path $models 'YZX5.replay.json') 'private'
        $result = & $packScript -ModelSourceDir $models -SourceDir $deploy -Version '3.0.1' -OutputDirectory $packOutput `
            -Product $product -Executable $executable -Label 'fixture'
        Assert-True (Test-Path -LiteralPath $result.Archive) 'ZIP was not created.'
        Assert-True (Test-Path -LiteralPath ($result.Archive + '.sha256')) 'ZIP checksum sidecar was not created.'
        Assert-True ((Get-FileHash -LiteralPath $result.Archive -Algorithm SHA256).Hash -eq $result.SHA256) 'Returned ZIP hash is wrong.'
        $zip = [IO.Compression.ZipFile]::OpenRead($result.Archive)
        try {
            $names = @($zip.Entries | ForEach-Object { $_.FullName.Replace('\', '/') })
            foreach ($required in @("$product-3.0.1-win64-fixture-", "/$executable", '/config/core-defaults.ini', '/data/QSS/theme.qss', '/data/QSS/LICENSE', '/config/BUILD-INFO.json', '/config/SHA256SUMS.txt',
                    '/lib/msvcp140.dll', '/lib/Qt6Core.dll', '/lib/plugins/platforms/qwindows.dll', '/docs/LICENSE', '/Updater/UpdateClient.ps1', '/Updater/Updater.Core.psm1')) {
                Assert-True ([bool]($names | Where-Object { $_.Contains($required) })) "Expected packaged path missing: $required"
            }
            $files = @($names | ForEach-Object { $_.Substring($_.IndexOf('/') + 1) })
            Assert-True ((@($files -notmatch '/') -join ',') -eq $executable) 'Only the launcher belongs at the root.'
            Assert-True (-not ($files -match '\.dll$' -notmatch '^lib/')) 'DLL outside lib.'
            foreach ($path in Get-BundledModelPaths) {
                Assert-True ($path -in $files) "Missing bundled model: $path"
            }
            $jsonEntry = $zip.Entries | Where-Object { $_.FullName -like '*/data/Model/YZX5.json' }
            $reader = [IO.StreamReader]::new($jsonEntry.Open())
            try { Assert-True ($reader.ReadToEnd() -notmatch 'referenceNm|secret') 'Private YZX fields leaked.' }
            finally { $reader.Dispose() }
            foreach ($forbidden in @('YZX5.replay.json', 'parameters.ini', 'private.ini', 'private.stl', 'capture.csv', 'runtime.log', 'debug.pdb', 'Qt6Cored.dll', 'QVTKWidgetPlugind.dll', 'vtkCommonCore-9.7d.dll', 'test_runner.exe')) {
                Assert-True (-not [bool]($names | Where-Object { $_.EndsWith($forbidden, [StringComparison]::OrdinalIgnoreCase) })) "Private/build file leaked into package: $forbidden"
            }
        }
        finally { $zip.Dispose() }
        $packageRepo = Join-Path $testRoot 'pack-repository'
        & $publishScript -PackagePath $result.Archive -Version '3.0.1' -Repository $packageRepo `
            -Product $product -Executable $executable -ReleaseNotes 'Fixture update notes' | Out-Null
        Assert-True (Test-Path -LiteralPath (Join-Path $packageRepo 'manifest.json')) 'Publisher rejected packed archive.'
        Assert-True ((Read (Join-Path $packageRepo 'manifest.json') | ConvertFrom-Json).releaseNotes -eq 'Fixture update notes') 'Publisher did not persist update notes.'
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
    Put (Join-Path $payload 'data/Model/LeftWing2_new.stl') 'new-wing'
    Put (Join-Path $payload 'data/Model/YZX5.json') 'default-geometry'
    Put (Join-Path $payload 'data/model.stl') 'PUBLISHER PRIVATE MODEL'
    Put (Join-Path $payload 'Qt6Core.dll') 'new-dll'
    Put (Join-Path $payload 'plugins/plugin.dll') 'new-plugin'
    Put (Join-Path $payload 'z-locked.dll') 'new-locked'
    [IO.File]::WriteAllBytes((Join-Path $payload $executable), $exeBytes)
    Put (Join-Path $install 'config/parameters.ini') 'local-config'
    Put (Join-Path $install 'config/core-defaults.ini') 'old-defaults'
    Put (Join-Path $install 'data/Model/YZX5.json') 'local-profile'
    Put (Join-Path $install 'data/model.stl') 'local-model'
    Put (Join-Path $install 'Qt6Core.dll') 'old-dll'
    Put (Join-Path $install 'obsolete.dll') 'keep-old-unmanaged'
    Put (Join-Path $install 'z-locked.dll') 'old-locked'
    $package = Join-Path $testRoot 'valid.zip'
    [IO.Compression.ZipFile]::CreateFromDirectory((Split-Path -Parent $payload), $package)
    Case 'Publish immutable package and manifest' { Publish $package }
    $savedManifest = Read (Join-Path $repository 'manifest.json')
    $portProbe = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
    $portProbe.Start()
    $port = $portProbe.LocalEndpoint.Port
    $portProbe.Stop()
    $manifestUrl = [uri]"http://localhost:$port/manifest.json"
    $hostExecutable = (Get-Process -Id $PID).Path
    $command = "& '" + (Join-Path $updater 'Serve-Updates.ps1').Replace("'", "''") + "' -Root '" + $repository.Replace("'", "''") + "' -Prefix 'http://localhost:$port/'"
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
    $server = Start-Process -FilePath $hostExecutable -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-EncodedCommand', $encoded) `
        -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $testRoot 'server.log') -RedirectStandardError (Join-Path $testRoot 'server-error.log')
    $ready = $false
    for ($i = 0; $i -lt 40; $i++) {
        if ($server.HasExited) { throw (Read (Join-Path $testRoot 'server-error.log')) }
        try {
            $null = Invoke-WebRequest -Uri $manifestUrl -UseBasicParsing -TimeoutSec 1
            $ready = $true; break
        }
        catch { Start-Sleep -Milliseconds 100 }
    }
    Assert-True $ready 'Server did not become ready.'
    Case 'Server GET/HEAD and private file rejection' {
        $response = Invoke-WebRequest -Uri $manifestUrl -Method HEAD -UseBasicParsing
        Assert-True ($response.StatusCode -eq 200) 'HEAD failed.'
        Expect-Failure { Invoke-WebRequest -Uri "http://localhost:$port/publish.lock" -UseBasicParsing } '404'
        Expect-Failure { Invoke-WebRequest -Uri "http://localhost:$port/manifest.json" -Method POST -UseBasicParsing } '405'
    }
    Case 'HTTP requires explicit opt-in' {
        Expect-Failure { & $clientScript -ManifestUrl $manifestUrl -InstallDir $install -Executable $executable -Product $product } 'HTTPS'
    }
    Case 'Download and check without changing installation' {
        $result = Client -Check
        Assert-True ($result.Status -eq 'Checked') 'Check status missing.'
        Assert-True ((Read (Join-Path $install 'Qt6Core.dll')) -eq 'old-dll') 'Check modified files.'
    }
    Case 'Expected release details reject a changed manifest' {
        $expectedHash = ($savedManifest | ConvertFrom-Json).sha256
        Expect-Failure {
            & $clientScript -ManifestUrl $manifestUrl -InstallDir $install -Product $product -Executable $executable `
                -AllowInsecureHttp -CheckOnly -ExpectedVersion '3.0.0' -ExpectedSha256 $expectedHash
        } 'release changed after the update check'
    }
    Case 'Hash mismatch rejected before application changes' {
        $bad = $savedManifest | ConvertFrom-Json; $bad.sha256 = '0' * 64
        Write-UpdateJson (Join-Path $repository 'manifest.json') $bad
        Expect-Failure { Client } 'SHA-256 mismatch'
        Assert-True ((Read (Join-Path $install 'Qt6Core.dll')) -eq 'old-dll') 'Hash mismatch changed files.'
        Put (Join-Path $repository 'manifest.json') $savedManifest
    }
    Case 'Cross-origin package and executable mismatch rejected' {
        $bad = $savedManifest | ConvertFrom-Json; $bad.packageUrl = 'http://example.invalid/package.zip'
        Write-UpdateJson (Join-Path $repository 'manifest.json') $bad
        Expect-Failure { Client } 'same origin'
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
        Assert-True ((Read (Join-Path $install 'Qt6Core.dll')) -eq 'old-dll') 'DLL not restored.'
        Assert-True ((Read (Join-Path $install 'config/core-defaults.ini')) -eq 'old-defaults') 'Defaults not restored.'
        Assert-True (-not (Test-Path -LiteralPath (Join-Path $install 'plugins/plugin.dll'))) 'New file not removed.'
        Assert-True (-not (Test-Path -LiteralPath ($install + '.updater\pending.json'))) 'Successful rollback left pending state.'
    }
    Case 'Interrupted update blocks install and supports explicit recovery' {
        $state = $install + '.updater'; $tx = 'transaction-interrupted'
        $backup = Join-Path $state ($tx + '\backup\Qt6Core.dll')
        Put $backup 'old-dll'
        Put (Join-Path $install 'Qt6Core.dll') 'partially-written'
        Put (Join-Path $install 'unexpected-new.dll') 'do-not-delete-user-data'
        Write-UpdateJson (Join-Path $state 'pending.json') @{
            installPath = $install; transaction = $tx
            entries = @(
                @{ path = 'Qt6Core.dll'; existed = $true; originalHash = (Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash; newHash = '0' * 64 },
                @{ path = 'unexpected-new.dll'; existed = $false; originalHash = $null; newHash = (Get-FileHash -InputStream ([IO.MemoryStream]::new([Text.Encoding]::UTF8.GetBytes('expected-new-version'))) -Algorithm SHA256).Hash }
            )
        }
        Expect-Failure { Client } 'Interrupted update'
        Expect-Failure { & $clientScript -InstallDir $install -Executable $executable -Recover } 'Unexpected file appeared'
        Assert-True ((Read (Join-Path $install 'unexpected-new.dll')) -eq 'do-not-delete-user-data') 'Recovery overwrote unrelated data.'
        Put (Join-Path $install 'unexpected-new.dll') 'expected-new-version'
        $result = & $clientScript -InstallDir $install -Executable $executable -Recover
        Assert-True ($result.Status -eq 'Recovered') 'Recovery failed.'
        Assert-True ((Read (Join-Path $install 'Qt6Core.dll')) -eq 'old-dll') 'Recovery did not restore bytes.'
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
        Assert-True ((Read (Join-Path $install 'Qt6Core.dll')) -eq 'new-dll') 'DLL not updated.'
        Assert-True ((Read (Join-Path $install 'plugins/plugin.dll')) -eq 'new-plugin') 'New plugin missing.'
        Assert-True ((Read (Join-Path $install 'config/parameters.ini')) -eq 'local-config') 'Local parameters overwritten.'
        Assert-True ((Read (Join-Path $install 'data/Model/LeftWing2_new.stl')) -eq 'new-wing') 'Default wing missing.'
        Assert-True ((Read (Join-Path $install 'data/Model/YZX5.json')) -eq 'local-profile') 'Local profile overwritten.'
        Assert-True ((Read (Join-Path $install 'data/model.stl')) -eq 'local-model') 'Local model overwritten.'
        Assert-True ((Read (Join-Path $install 'config/core-defaults.ini')) -eq 'new-defaults') 'Defaults did not update.'
        Assert-True ((Read (Join-Path $install 'obsolete.dll')) -eq 'keep-old-unmanaged') 'Unmanaged file deleted.'
        Assert-True ((Read (Join-Path $result.BackupDir 'Qt6Core.dll')) -eq 'old-dll') 'Backup missing.'
        $installed = Get-Content -LiteralPath (Join-Path ($install + '.updater') 'installed.json') -Raw | ConvertFrom-Json
        Assert-True ($installed.version -eq '3.0.1') 'Installed version record missing.'
        $transaction = Split-Path -Parent $result.BackupDir
        Assert-True (-not (Test-Path -LiteralPath (Join-Path $transaction 'package.zip'))) 'Staged archive was not cleaned.'
        for ($i = 0; $i -lt 30 -and -not (Test-Path -LiteralPath (Join-Path $install 'started.txt')); $i++) { Start-Sleep -Milliseconds 100 }
        Assert-True (Test-Path -LiteralPath (Join-Path $install 'started.txt')) 'Application did not launch in install directory.'
    }
    Case 'Republish atomically and apply same release again' { Publish $package; Assert-True ((Client).Status -eq 'Installed') 'Reapply failed.' }
}
finally {
    if ($held) { $held.Dispose() }
    foreach ($process in @($server, $script:child, $script:outside)) {
        if ($process -and -not $process.HasExited) { $process.Kill(); $null = $process.WaitForExit(5000) }
    }
    $report = @{ PowerShell = $PSVersionTable.PSVersion.ToString(); results = @($results.ToArray()); recordedAt = [DateTime]::UtcNow.ToString('o') }
    Write-UpdateJson (Join-Path $testRoot 'results.json') $report
    Write-Host "Results: $testRoot"
}
