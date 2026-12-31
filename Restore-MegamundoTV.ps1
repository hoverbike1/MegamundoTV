. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'restore-runner.ps1')
if (Get-Process vodka,vodka-coop -ErrorAction SilentlyContinue) { throw 'Close VODKA first.' }
$paths = Get-RunnerPaths
Restore-TvRunner $paths (Get-TvHome)
Write-Host 'Original runner plugins restored.'
