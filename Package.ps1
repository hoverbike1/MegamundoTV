[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$OutputDirectory, [string]$Version = '0.1.3')
. (Join-Path $PSScriptRoot 'common.ps1')
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw 'Use a numeric version such as 0.1.0.' }
$OutputDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$zipPath = Join-Path $OutputDirectory "MegamundoTV-$Version.zip"
if (Test-Path -LiteralPath $zipPath) { throw 'Output already exists.' }
$files = @(
    'README.md','CREDITS.md','build.cmd','write-manifest.ps1','Package.ps1','common.ps1',
    'src/LICENSE-ViceTV.txt','src/LICENSE-VISE.txt','src/LICENSE-ViceBox.txt',
    'runner.example.json','Start-MegamundoTV.ps1','Run-MegamundoTV-Protected.ps1',
    'Restore-MegamundoTV.ps1','restore-runner.ps1','Install-FirewallRules.ps1',
    'update_playlist.py','src/channel_loop.cpp','src/channel_media.h',
    'src/channel_audio.h','src/channel_pcm.h','src/channel_track.h','src/channel_tracker.h',
    'src/inactive.cpp','src/LICENSE-YuTV.txt','tests/check_tracker.cpp','tests/check_pcm.cpp',
    'tests/check_channel_media.cpp','tests/check_channel_audio.cpp','tests/test_update_playlist.py',
    'bin/megamundo-tv.asi','bin/inactive.asi','bin/sha256.json'
)
foreach ($file in $files) {
    if (-not (Test-Path -LiteralPath (Join-Path $PSScriptRoot $file) -PathType Leaf)) { throw "Missing $file" }
}
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'bin/sha256.json') -Raw | ConvertFrom-Json
foreach ($name in @('megamundo-tv.asi','inactive.asi')) {
    if ((Get-Sha256 (Join-Path $PSScriptRoot "bin/$name")) -ne $manifest.$name) { throw "Checksum mismatch: $name" }
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive = [IO.Compression.ZipFile]::Open($zipPath,[IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in $files) {
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive,(Join-Path $PSScriptRoot $file),$file)
    }
} finally { $archive.Dispose() }
Write-Host "Created $zipPath"
Write-Host "SHA256 $(Get-Sha256 $zipPath)"
