function Restore-TvRunner($Paths, [string]$HomePath) {
    $backup = Join-Path $HomePath 'runner-backup'
    $journalPath = Join-Path $backup 'journal.json'
    if (-not (Test-Path -LiteralPath $journalPath -PathType Leaf)) { throw 'No recovery journal found.' }
    Assert-NoReparse $backup
    $journal = Get-Content -LiteralPath $journalPath -Raw | ConvertFrom-Json
    if ($journal.Runner -ne $Paths.Runner) { throw 'Recovery journal belongs to another runner.' }
    $slots = @('fixed-tv-bink.asi','fixed-tv-observer.asi')
    foreach ($slot in $slots) {
        $entry = $journal.Slots.$slot
        $saved = Join-Path $backup $slot
        $target = Join-Path $Paths.Plugins $slot
        Assert-NoReparse $target
        if (-not $entry -or ($entry.Original -and (Get-Sha256 $saved) -ne $entry.Original)) { throw "Invalid backup: $slot" }
        $current = if (Test-Path -LiteralPath $target -PathType Leaf) { Get-Sha256 $target } else { $null }
        if ($current -ne $entry.Original -and $current -ne $entry.Installed) {
            throw "Runner slot changed since installation: $slot. Backup retained at $backup"
        }
    }
    foreach ($slot in $slots) {
        $entry = $journal.Slots.$slot
        $target = Join-Path $Paths.Plugins $slot
        if ($entry.Original) {
            Copy-Item -LiteralPath (Join-Path $backup $slot) -Destination $target -Force
        } elseif (Test-Path -LiteralPath $target -PathType Leaf) { Remove-Item -LiteralPath $target }
    }
    foreach ($slot in $slots) {
        $saved = Join-Path $backup $slot
        if (Test-Path -LiteralPath $saved -PathType Leaf) { Remove-Item -LiteralPath $saved }
    }
    Remove-Item -LiteralPath $journalPath
    [IO.Directory]::Delete($backup)
}
