[CmdletBinding()]
param(
    [string]$Root = (Join-Path $PSScriptRoot 'Repository'),
    [string]$Prefix = 'http://localhost:8765/'
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
Import-Module (Join-Path $PSScriptRoot 'Updater.Core.psm1') -Force -DisableNameChecking
$rootPath = [IO.Path]::GetFullPath($Root)
Assert-PlainPath $rootPath
if (-not (Test-Path -LiteralPath $rootPath -PathType Container)) { throw "Repository not found: $rootPath" }
if (-not $Prefix.EndsWith('/')) { throw 'Prefix must end with /.' }
$listener = [Net.HttpListener]::new()
$listener.Prefixes.Add($Prefix)
try {
    $listener.Start()
    Write-Host "Serving manifest.json and packages/*.zip from $rootPath on $Prefix"
    while ($listener.IsListening) {
        $context = $listener.GetContext()
        try {
            if ($context.Request.HttpMethod -notin @('GET', 'HEAD')) {
                $context.Response.StatusCode = 405
                continue
            }
            $relative = [Uri]::UnescapeDataString($context.Request.Url.AbsolutePath.TrimStart('/'))
            # A dedicated repository is the only served directory; never expose scripts, logs or backups.
            if ($relative -cne 'manifest.json' -and $relative -cnotmatch '^packages/[a-f0-9]{64}\.zip$') {
                $context.Response.StatusCode = 404
                continue
            }
            $filePath = Join-SafePath $rootPath $relative
            if (-not (Test-Path -LiteralPath $filePath -PathType Leaf)) {
                $context.Response.StatusCode = 404
                continue
            }
            $stream = [IO.File]::Open($filePath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
            try {
                $context.Response.ContentLength64 = $stream.Length
                $context.Response.ContentType = if ($relative -eq 'manifest.json') { 'application/json; charset=utf-8' } else { 'application/zip' }
                $context.Response.Headers['Cache-Control'] = if ($relative -eq 'manifest.json') { 'no-store' } else { 'public, max-age=31536000, immutable' }
                $context.Response.Headers['X-Content-Type-Options'] = 'nosniff'
                if ($context.Request.HttpMethod -eq 'GET') { $stream.CopyTo($context.Response.OutputStream) }
            }
            finally { $stream.Dispose() }
        }
        catch {
            Write-Warning $_.Exception.Message
            try { $context.Response.StatusCode = 500 } catch { }
        }
        finally { $context.Response.Close() }
    }
}
finally { $listener.Close() }
