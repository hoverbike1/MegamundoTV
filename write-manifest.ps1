$ErrorActionPreference = 'Stop'
function Get-FileSha256([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','') }
    finally { $stream.Dispose(); $sha.Dispose() }
}
$manifest = @{}
foreach ($name in @('megamundo-tv.asi','inactive.asi')) {
    $manifest[$name] = Get-FileSha256 (Join-Path $PSScriptRoot "bin\$name")
}
$manifest | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $PSScriptRoot 'bin\sha256.json') -Encoding UTF8
