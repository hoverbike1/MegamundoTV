$ErrorActionPreference = 'Stop'
$PinnedVodka = '286FD48DE30C2EE1638CFD88CF37002E3E44A0B69317090CFB2F46845283426D'
$PinnedGame = 'E95020B2FA4A721DB3DF59FDECF75621730AC559D8835252F6C3B658D5A08993'
function Get-Sha256([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','') }
    finally { $stream.Dispose(); $sha.Dispose() }
}
function Get-TvHome {
    if ($env:MEGAMUNDO_TV_HOME) { return [IO.Path]::GetFullPath($env:MEGAMUNDO_TV_HOME) }
    return Join-Path $env:LOCALAPPDATA 'MegamundoTV'
}
function Assert-NoReparse([string]$Path) {
    $p = [IO.Path]::GetFullPath($Path)
    while ($p) {
        if (Test-Path -LiteralPath $p) {
            if ((Get-Item -LiteralPath $p -Force).Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Runner paths may not contain links or junctions: $p"
            }
        }
        $parent = [IO.Directory]::GetParent($p)
        if (-not $parent) { break }
        $p = $parent.FullName
    }
}
function Get-RunnerPaths {
    $config = Join-Path $PSScriptRoot 'runner.json'
    if (-not (Test-Path -LiteralPath $config -PathType Leaf)) {
        throw 'Copy runner.example.json to runner.json and set the two directories first.'
    }
    $settings = Get-Content -LiteralPath $config -Raw -Encoding UTF8 | ConvertFrom-Json
    $runner = (Resolve-Path -LiteralPath $settings.RunnerDirectory).Path.TrimEnd('\')
    $game = (Resolve-Path -LiteralPath $settings.GameDirectory).Path.TrimEnd('\')
    $r = $runner + '\'; $g = $game + '\'
    if ($r.StartsWith($g,[StringComparison]::OrdinalIgnoreCase) -or
        $g.StartsWith($r,[StringComparison]::OrdinalIgnoreCase)) {
        throw 'Runner and game directories must be separate.'
    }
    Assert-NoReparse $runner
    Assert-NoReparse $game
    $app = Join-Path $runner 'app'
    $plugins = Join-Path $app 'plugins'
    Assert-NoReparse $plugins
    foreach ($dir in @('data','cache','shader-replace','dlss','streamline','mods')) {
        Assert-NoReparse (Join-Path $app $dir)
    }
    if (-not (Test-Path -LiteralPath $plugins -PathType Container)) { throw 'Isolated runner plugins directory missing.' }
    if ((Join-Path $plugins 'fixed-tv-channel-loop.log').Length -ge 260) {
        throw 'Choose a shorter isolated runner path. The plugin needs a log path under 260 characters.'
    }
    $exe = Join-Path $app 'vodka.exe'
    $gameExe = Join-Path $game 'game_scarlett_master.exe'
    if ((Get-Sha256 $exe) -ne $PinnedVodka -or (Get-Sha256 $gameExe) -ne $PinnedGame) {
        throw 'Unsupported runner or game image. This release only supports the pinned build.'
    }
    foreach ($file in @('profiles\1.0.2.1.json','profiles\natives.1.0.2.1.json','xinput1_4.dll','vise_core.dll','ViceHook.dll')) {
        if (-not (Test-Path -LiteralPath (Join-Path $app $file) -PathType Leaf)) {
            throw "Missing $file under app. Check the VISE 1.2.1 installation and game profiles."
        }
    }
    return @{ Runner=$runner; Game=$game; App=$app; Plugins=$plugins; Exe=$exe; GameExe=$gameExe }
}
function Assert-OfflineFirewall([string]$Exe) {
    foreach ($profile in Get-NetFirewallProfile) {
        if (-not $profile.Enabled) { throw 'Windows Firewall must be enabled for every profile.' }
    }
    foreach ($direction in @('Inbound','Outbound')) {
        $found = $false
        $rules = Get-NetFirewallRule -PolicyStore ActiveStore -Enabled True -Action Block -Direction $direction
        foreach ($rule in $rules) {
            if ($rule.Profile -ne 'Any' -and [string]$rule.Profile -ne 'Domain, Private, Public') { continue }
            $filter = $rule | Get-NetFirewallApplicationFilter
            if ($filter.Program -and [string]::Equals($filter.Program,$Exe,[StringComparison]::OrdinalIgnoreCase)) {
                $found = $true; break
            }
        }
        if (-not $found) { throw "Missing $direction firewall block. Run Install-FirewallRules.ps1 as administrator." }
    }
}
