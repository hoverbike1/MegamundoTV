[CmdletBinding()]
param([switch]$SkipUpdate)
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'restore-runner.ps1')
if (Get-Process vodka,vodka-coop -ErrorAction SilentlyContinue) { throw 'Close VODKA first.' }
$paths = Get-RunnerPaths
Assert-OfflineFirewall $paths.Exe
$homePath = Get-TvHome
Assert-NoReparse $homePath
$homePrefix = [IO.Path]::GetFullPath($homePath).TrimEnd('\') + '\'
$gamePrefix = $paths.Game.TrimEnd('\') + '\'
if ($homePrefix.StartsWith($gamePrefix,[StringComparison]::OrdinalIgnoreCase) -or
    $gamePrefix.StartsWith($homePrefix,[StringComparison]::OrdinalIgnoreCase)) {
    throw 'TV data and game directories must be separate.'
}
$backup = Join-Path $homePath 'runner-backup'
if (Test-Path -LiteralPath $backup) { throw 'A previous session needs recovery. Run Restore-MegamundoTV.ps1 first.' }
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'bin\sha256.json') -Raw | ConvertFrom-Json
foreach ($name in @('megamundo-tv.asi','inactive.asi')) {
    $file = Join-Path $PSScriptRoot "bin\$name"
    if ((Get-Sha256 $file) -ne $manifest.$name) { throw "Plugin checksum mismatch: $name" }
}
if (-not $SkipUpdate) {
    $python = Get-Command python.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $python) { Write-Warning 'Python 3 was not found. Using the last working playlist if available.' }
    else {
        try {
            & $python.Source -X utf8 (Join-Path $PSScriptRoot 'update_playlist.py')
            if ($LASTEXITCODE -ne 0) { Write-Warning 'Update failed. Using the last working playlist if available.' }
        } catch { Write-Warning "Update failed. $($_.Exception.Message)" }
    }
}
$list = Join-Path $homePath 'fixed-channel.lst'
if (-not (Test-Path -LiteralPath $list -PathType Leaf) -or
    -not (Get-Content -LiteralPath $list -Encoding UTF8 | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Leaf) } | Select-Object -First 1)) {
    throw 'No playable TV clips are ready. Check the updater and its dependencies.'
}
$slots = @{ 'fixed-tv-bink.asi' = 'megamundo-tv.asi'; 'fixed-tv-observer.asi' = 'inactive.asi' }
$journal = @{ Runner = $paths.Runner; Slots = @{} }
foreach ($slot in $slots.Keys) {
    $target = Join-Path $paths.Plugins $slot
    Assert-NoReparse $target
    $original = if (Test-Path -LiteralPath $target -PathType Leaf) { Get-Sha256 $target } else { $null }
    $journal.Slots[$slot] = @{ Original = $original; Installed = $manifest.($slots[$slot]) }
}
New-Item -ItemType Directory -Path $backup -ErrorAction Stop | Out-Null
try {
    foreach ($slot in $slots.Keys) {
        if ($journal.Slots[$slot].Original) {
            Copy-Item -LiteralPath (Join-Path $paths.Plugins $slot) -Destination (Join-Path $backup $slot)
        }
    }
    $journal | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $backup 'journal.json') -Encoding UTF8
} catch {
    foreach ($slot in $slots.Keys) {
        $saved = Join-Path $backup $slot
        if (Test-Path -LiteralPath $saved -PathType Leaf) { Remove-Item -LiteralPath $saved }
    }
    $partial = Join-Path $backup 'journal.json'
    if (Test-Path -LiteralPath $partial -PathType Leaf) { Remove-Item -LiteralPath $partial }
    [IO.Directory]::Delete($backup)
    throw
}
try {
    foreach ($slot in $slots.Keys) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot ('bin\' + $slots[$slot])) -Destination (Join-Path $paths.Plugins $slot) -Force
    }
    & (Join-Path $PSScriptRoot 'Run-MegamundoTV-Protected.ps1') -PlaylistPath $list
} finally {
    if (Get-Process vodka,vodka-coop -ErrorAction SilentlyContinue) {
        Write-Warning "VODKA is still running. Restore the runner after it closes using Restore-MegamundoTV.ps1."
    } else { Restore-TvRunner $paths $homePath }
}
