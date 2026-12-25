Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Get-BundledModelPaths {
    'data/Model/LeftWing2_new.stl'
    'data/Model/imu_flat_reference_800x400mm.stl'
    'data/Model/imu_membrane_1000x1000mm.stl'
    'data/Model/YZX5.stl'
    'data/Model/YZX5.json'
}

function Assert-PlainPath([string]$Path) {
    $current = [IO.Path]::GetFullPath($Path)
    while ($current) {
        if (Test-Path -LiteralPath $current) {
            if ((Get-Item -LiteralPath $current -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Reparse points are not allowed: $current"
            }
        }
        $parent = [IO.Path]::GetDirectoryName($current)
        if ($parent -eq $current) { break }
        $current = $parent
    }
}

function Assert-RelativePath([string]$Path) {
    if ([string]::IsNullOrWhiteSpace($Path) -or $Path.StartsWith('/') -or $Path.StartsWith('\')) {
        throw "Invalid relative path: $Path"
    }
    foreach ($part in $Path.Replace('\', '/').Split('/')) {
        if (-not $part -or $part -in @('.', '..') -or $part -match '[<>:"|?*\x00-\x1f]' -or
            $part.EndsWith('.') -or $part.EndsWith(' ') -or
            $part -match '^(?i:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)') {
            throw "Invalid Windows path: $Path"
        }
    }
}

function Join-SafePath([string]$Root, [string]$Relative) {
    Assert-RelativePath $Relative
    $base = [IO.Path]::GetFullPath($Root).TrimEnd('\') + '\'
    $result = [IO.Path]::GetFullPath((Join-Path $base $Relative.Replace('/', '\')))
    if (-not $result.StartsWith($base, [StringComparison]::OrdinalIgnoreCase)) { throw "Path escapes root: $Relative" }
    Assert-PlainPath $result
    return $result
}

function Test-GitHubReleaseUrl([uri]$Url) {
    if (-not $Url -or -not $Url.IsAbsoluteUri -or $Url.UserInfo -or $Url.Fragment -or
        $Url.Scheme -ine 'https' -or -not $Url.IsDefaultPort -or
        $Url.Host -notin @('github.com', 'www.github.com')) {
        return $false
    }
    $parts = @($Url.AbsolutePath.Trim('/').Split('/', [StringSplitOptions]::RemoveEmptyEntries))
    if ($parts.Count -ne 6 -or $parts[2] -cne 'releases' -or
        $parts[0] -notmatch '^[A-Za-z0-9_.-]+$' -or $parts[1] -notmatch '^[A-Za-z0-9_.-]+$' -or
        $parts[5] -eq '') {
        return $false
    }
    return (($parts[3] -ceq 'latest' -and $parts[4] -ceq 'download') -or
            ($parts[3] -ceq 'download' -and $parts[4] -ne ''))
}

function Test-GitHubReleasePair([uri]$ManifestUrl, [uri]$PackageUrl) {
    if (-not (Test-GitHubReleaseUrl $ManifestUrl) -or
        -not (Test-GitHubReleaseUrl $PackageUrl)) { return $false }
    $manifestParts = @($ManifestUrl.AbsolutePath.Trim('/').Split('/', [StringSplitOptions]::RemoveEmptyEntries))
    $packageParts = @($PackageUrl.AbsolutePath.Trim('/').Split('/', [StringSplitOptions]::RemoveEmptyEntries))
    return $manifestParts[0].Equals($packageParts[0], [StringComparison]::OrdinalIgnoreCase) -and
           $manifestParts[1].Equals($packageParts[1], [StringComparison]::OrdinalIgnoreCase)
}

function Test-GitHubRedirectTarget([uri]$InitialUrl, [uri]$TargetUrl) {
    if (-not (Test-GitHubReleaseUrl $InitialUrl) -or -not $TargetUrl -or
        -not $TargetUrl.IsAbsoluteUri -or $TargetUrl.UserInfo -or $TargetUrl.Fragment -or
        $TargetUrl.Scheme -ine 'https' -or -not $TargetUrl.IsDefaultPort) { return $false }
    $allowedHosts = @('github.com', 'www.github.com', 'release-assets.githubusercontent.com',
                     'objects.githubusercontent.com', 'github-releases.githubusercontent.com')
    if ($TargetUrl.Host -notin $allowedHosts) { return $false }
    if ($TargetUrl.Host -in @('github.com', 'www.github.com')) {
        if (-not (Test-GitHubReleasePair $InitialUrl $TargetUrl)) { return $false }
        $initialPath = $InitialUrl.AbsolutePath.TrimEnd('/')
        $targetPath = $TargetUrl.AbsolutePath.TrimEnd('/')
        if ($initialPath.Equals($targetPath, [StringComparison]::OrdinalIgnoreCase)) { return $true }
        $initialParts = @($InitialUrl.AbsolutePath.Trim('/').Split('/', [StringSplitOptions]::RemoveEmptyEntries))
        $targetParts = @($TargetUrl.AbsolutePath.Trim('/').Split('/', [StringSplitOptions]::RemoveEmptyEntries))
        return $initialParts[3] -ceq 'latest' -and $targetParts[3] -ceq 'download' -and
               $initialParts[5].Equals($targetParts[5], [StringComparison]::OrdinalIgnoreCase)
    }
    return $true
}

function Assert-UpdateUrl([uri]$Url, [uri]$Origin, [bool]$AllowHttp, [bool]$AllowGitHubRelease = $false) {
    if (-not $Url.IsAbsoluteUri -or $Url.UserInfo -or $Url.Fragment -or
        ($Url.Scheme -ne 'https' -and -not ($AllowHttp -and $Url.Scheme -eq 'http'))) {
        throw 'Use HTTPS URLs without userinfo/fragments; trusted LAN HTTP requires -AllowInsecureHttp.'
    }
    if ($Origin -and $Url.GetLeftPart([UriPartial]::Authority) -ne $Origin.GetLeftPart([UriPartial]::Authority)) {
        if (-not ($AllowGitHubRelease -and (Test-GitHubReleasePair $Origin $Url))) {
            throw 'Manifest and package must use the same origin or the same GitHub repository release path.'
        }
    }
}

function Receive-UpdateFile([uri]$Url, [string]$Destination, [long]$MaxBytes,
                            [int]$TimeoutSeconds = 600, [bool]$AllowGitHubRedirect = $false) {
    Add-Type -AssemblyName System.Net.Http
    if ([enum]::GetNames([Net.SecurityProtocolType]) -contains 'Tls12') {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    }
    $handler = [Net.Http.HttpClientHandler]::new()
    $handler.AllowAutoRedirect = $false
    $client = [Net.Http.HttpClient]::new($handler)
    $client.Timeout = [TimeSpan]::FromSeconds($TimeoutSeconds)
    $cancel = [Threading.CancellationTokenSource]::new([TimeSpan]::FromSeconds($TimeoutSeconds))
    $response = $null
    $output = $null
    $inputStream = $null
    try {
        $currentUrl = $Url
        $redirects = 0
        while ($true) {
            $response = $client.GetAsync($currentUrl, [Net.Http.HttpCompletionOption]::ResponseHeadersRead, $cancel.Token).GetAwaiter().GetResult()
            $status = [int]$response.StatusCode
            if ($status -ge 300 -and $status -lt 400) {
                $location = $response.Headers.Location
                if (-not $location -or $redirects -ge 5) {
                    throw "HTTP ${status}: redirect limit or missing Location header."
                }
                $nextUrl = [Uri]::new($currentUrl, $location)
                if (-not $AllowGitHubRedirect -or -not (Test-GitHubRedirectTarget $Url $nextUrl)) {
                    throw "HTTP ${status}: redirect target is not an allowed GitHub release host: $nextUrl"
                }
                $response.Dispose()
                $response = $null
                $currentUrl = $nextUrl
                $redirects++
                continue
            }
            if ($status -ne 200) { throw "HTTP ${status}: $currentUrl" }
            break
        }
        if ($response.Content.Headers.ContentLength -gt $MaxBytes) { throw 'Download exceeds size limit.' }
        $inputStream = $response.Content.ReadAsStreamAsync().GetAwaiter().GetResult()
        $output = [IO.File]::Open($Destination, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
        $buffer = New-Object byte[] 65536
        [long]$total = 0
        while (($count = $inputStream.ReadAsync($buffer, 0, $buffer.Length, $cancel.Token).GetAwaiter().GetResult()) -gt 0) {
            $total += $count
            if ($total -gt $MaxBytes) { throw 'Download exceeds size limit.' }
            $output.Write($buffer, 0, $count)
        }
    }
    finally {
        if ($output) { $output.Dispose() }
        if ($inputStream) { $inputStream.Dispose() }
        if ($response) { $response.Dispose() }
        $cancel.Dispose()
        $client.Dispose()
    }
}

function Expand-UpdateArchive([string]$ArchivePath, [string]$Destination, [string]$Executable) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [IO.Compression.ZipFile]::OpenRead($ArchivePath)
    try {
        $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        [long]$total = 0
        if ($archive.Entries.Count -gt 20000) { throw 'Archive has too many entries.' }
        foreach ($entry in $archive.Entries) {
            $name = $entry.FullName.Replace('\', '/').TrimEnd('/')
            Assert-RelativePath $name
            if (-not $seen.Add($name)) { throw "Duplicate archive path: $name" }
            $unixType = ($entry.ExternalAttributes -shr 16) -band 61440
            if ($unixType -eq 40960 -or ($entry.ExternalAttributes -band 1024)) { throw 'Archive links are not allowed.' }
            $total += $entry.Length
            if ($total -gt 4GB) { throw 'Uncompressed archive exceeds 4 GiB.' }
            $null = Join-SafePath $Destination $name
        }
        [IO.Compression.ZipFile]::ExtractToDirectory($ArchivePath, $Destination)
    }
    finally { $archive.Dispose() }
    if (Test-Path -LiteralPath (Join-SafePath $Destination $Executable) -PathType Leaf) { return $Destination }
    $children = @(Get-ChildItem -LiteralPath $Destination -Force)
    if ($children.Count -eq 1 -and $children[0].PSIsContainer -and
        (Test-Path -LiteralPath (Join-SafePath $children[0].FullName $Executable) -PathType Leaf)) {
        return $children[0].FullName
    }
    throw "Archive must contain $Executable at root or inside one wrapper directory."
}

function Stop-TargetApplication([string]$ExecutablePath, [int]$TimeoutSeconds, [bool]$MayForce) {
    $name = [IO.Path]::GetFileNameWithoutExtension($ExecutablePath)
    foreach ($process in @(Get-Process -Name $name -ErrorAction SilentlyContinue)) {
        if ($process.HasExited) { continue }
        $runningPath = $process.Path
        if (-not $runningPath) { throw "Cannot inspect process $($process.Id). Close it manually before updating." }
        if (-not $runningPath.Equals($ExecutablePath, [StringComparison]::OrdinalIgnoreCase)) { continue }
        if ($process.CloseMainWindow() -and $process.WaitForExit($TimeoutSeconds * 1000)) { continue }
        if ($process.HasExited) { continue }
        if (-not $MayForce) { throw 'Target application is running. Close it manually or explicitly use -ForceStop.' }
        $process.Kill()
        if (-not $process.WaitForExit(10000)) { throw 'Target process did not exit.' }
    }
}

function Write-UpdateJson([string]$Path, $Value) {
    Assert-PlainPath $Path
    $temp = $Path + '.tmp'
    Assert-PlainPath $temp
    $bytes = [Text.UTF8Encoding]::new($false).GetBytes(($Value | ConvertTo-Json -Depth 10))
    $stream = [IO.File]::Open($temp, [IO.FileMode]::Create, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try { $stream.Write($bytes, 0, $bytes.Length); $stream.Flush($true) }
    finally { $stream.Dispose() }
    try {
        if (Test-Path -LiteralPath $Path) {
            $backup = $Path + '.previous'
            if (Test-Path -LiteralPath $backup) { Remove-Item -LiteralPath $backup -Force }
            [IO.File]::Replace($temp, $Path, $backup)
            Remove-Item -LiteralPath $backup -Force
        }
        else { [IO.File]::Move($temp, $Path) }
    }
    finally { if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Force -ErrorAction SilentlyContinue } }
}

function Restore-UpdateTransaction([string]$InstallPath, [string]$StatePath) {
    $journalPath = Join-Path $StatePath 'pending.json'
    Assert-PlainPath $journalPath
    $journal = Get-Content -LiteralPath $journalPath -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($journal.installPath -ne $InstallPath) { throw 'Recovery journal installation mismatch.' }
    $transaction = Join-SafePath $StatePath $journal.transaction
    $entries = @($journal.entries)
    [Array]::Reverse($entries)
    $failures = @()
    foreach ($entry in $entries) {
        try {
            $target = Join-SafePath $InstallPath $entry.path
            if ($entry.existed) {
                $backup = Join-SafePath (Join-Path $transaction 'backup') $entry.path
                if ((Get-FileHash -LiteralPath $backup -Algorithm SHA256).Hash -ne $entry.originalHash) { throw "Invalid backup hash: $($entry.path)" }
                if ((Test-Path -LiteralPath $target -PathType Leaf) -and
                    (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -eq $entry.originalHash) { continue }
                Copy-Item -LiteralPath $backup -Destination $target -Force -ErrorAction Stop
            }
            elseif (Test-Path -LiteralPath $target -PathType Leaf) {
                if ((Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne $entry.newHash) {
                    throw "Unexpected file appeared during update: $($entry.path)"
                }
                Remove-Item -LiteralPath $target -Force -ErrorAction Stop
            }
        }
        catch { $failures += $_.Exception.Message }
    }
    if ($failures.Count) { throw "Rollback incomplete. Keep backups and retry -Recover after unlocking files: $($failures -join '; ')" }
    Remove-Item -LiteralPath $journalPath -Force
}

Export-ModuleMember -Function *
