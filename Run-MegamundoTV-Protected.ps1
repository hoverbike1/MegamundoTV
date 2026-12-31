[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$PlaylistPath)
. (Join-Path $PSScriptRoot 'common.ps1')
if (Get-Process vodka,vodka-coop -ErrorAction SilentlyContinue) { throw 'Close VODKA first.' }
$paths = Get-RunnerPaths
Assert-OfflineFirewall $paths.Exe
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'bin\sha256.json') -Raw | ConvertFrom-Json
foreach ($pair in @('fixed-tv-bink.asi=megamundo-tv.asi','fixed-tv-observer.asi=inactive.asi')) {
    $slot, $name = $pair.Split('=')
    if ((Get-Sha256 (Join-Path $paths.Plugins $slot)) -ne $manifest.$name) {
        throw "Protected runner plugin mismatch: $slot"
    }
}
if (-not (Test-Path -LiteralPath $PlaylistPath -PathType Leaf)) { throw 'TV playlist missing.' }
$start = [Diagnostics.ProcessStartInfo]::new()
$start.FileName = $paths.Exe
$start.Arguments = 'run "' + $paths.GameExe + '" --execute --console series-x'
$start.WorkingDirectory = $paths.App
$start.UseShellExecute = $false
$envs = $start.EnvironmentVariables
$envs['MEGAMUNDO_TV_PLAYLIST'] = [IO.Path]::GetFullPath($PlaylistPath)
$envs['LARP_GAME_DIR'] = $paths.Game
foreach ($pair in @('DATA_DIR=data','CACHE_DIR=cache','SHADER_REPLACE=shader-replace','DLSS_PATH=dlss','STREAMLINE_DIR=streamline','MODS_DIR=mods')) {
    $key, $value = $pair.Split('=')
    $envs["LARP_$key"] = Join-Path $paths.App $value
}
foreach ($pair in @('RESOLUTION=1920x1080','FRAME_RATE=60','UPSCALER=dlss','UPSCALER_SCALE=native','FRAME_GENERATION=off','FRAME_GENERATOR=dlss','REFLEX=off')) {
    $key, $value = $pair.Split('=')
    $envs["LARP_$key"] = $value
}
$envs.Remove('LARP_NO_MODS')
$process = [Diagnostics.Process]::Start($start)
if (-not $process) { throw 'Could not start the protected runner.' }
try { $process.WaitForExit(); $code = $process.ExitCode } finally { $process.Dispose() }
if ($code -ne 0) { throw "VODKA exited with code $code." }
