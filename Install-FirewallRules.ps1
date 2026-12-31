. (Join-Path $PSScriptRoot 'common.ps1')
$paths = Get-RunnerPaths
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw 'Run this script as administrator to create the two offline rules.'
}
foreach ($direction in @('Inbound','Outbound')) {
    $name = "MegamundoTV $direction $($paths.Exe)"
    if (Get-NetFirewallRule -DisplayName $name -ErrorAction SilentlyContinue) { continue }
    New-NetFirewallRule -DisplayName $name -Direction $direction -Program $paths.Exe -Action Block -Profile Any -Enabled True | Out-Null
}
Assert-OfflineFirewall $paths.Exe
Write-Host 'Offline rules verified.'
