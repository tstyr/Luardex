# Rebuild two settings pages with the same buttons read at different times relative to destruction.
# Use a fresh development process for each comparison. Never attach to a running application.
param(
    [Parameter(Mandatory)][string]$App,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{7,40}$')][string]$Commit,
    [ValidateSet('none','release','hold')][string]$Mode = 'hold',
    [ValidateRange(1,10000)][int]$Turns = 100,
    [ValidateRange(0,10000)][int]$PauseMs = 380,
    [string]$Probe = (Join-Path $PSScriptRoot '../../work/ninja/Release/SettingsLifetimeScenario.exe'),
    [switch]$AllowOtherWindows
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'LuardexHardware.psm1') -Force
$helper = (Resolve-Path -LiteralPath $Probe).Path
$modeName = $Mode.ToLowerInvariant()
$folder = Initialize-HardwareRun -App $App -Commit $Commit -AllowOtherWindows:$AllowOtherWindows
$csv = Join-Path $folder ("settings-{0}-{1}ms.csv" -f $modeName, $PauseMs)
if (Test-Path -LiteralPath $csv) { throw 'This run already has a CSV. Start again in a new second.' }
$owner = $null
$reader = $null
try {
    $owner = Start-Luardex -NoWait -Arguments @('--safe-mode','--keep-taskbar','--open','settings-general')
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        if ($owner.HasExited) { throw "The test instance exited with code $($owner.ExitCode)." }
        if ($clock.Elapsed.TotalSeconds -gt 15) { throw 'The settings window did not appear.' }
        Start-Sleep -Milliseconds 100
    } until (@(Get-LuardexWindow -Class Panel -Visible | Where-Object ProcessId -eq $owner.Id).Count)
    $reader = Start-Process -FilePath $helper -ArgumentList $owner.Id,$Turns,$PauseMs,$modeName -WindowStyle Hidden -PassThru -RedirectStandardOutput $csv
    if (!$reader.WaitForExit(30000 + $Turns * (1500 + $PauseMs))) { throw "Timeout. Partial samples in $csv" }
    $reader.WaitForExit() # Drain the redirected output before reading it.
    if ($reader.ExitCode) { throw "Settings probe exited with code $($reader.ExitCode). Partial samples in $csv" }
    if ($owner.HasExited) { throw "Luardex exited during the run with code $($owner.ExitCode)." }
} finally {
    if ($reader -and !$reader.HasExited) { $reader.Kill(); $reader.WaitForExit() }
    if ($owner -and !$owner.HasExited -and @(Get-LuardexProcess | Where-Object Id -eq $owner.Id).Count) {
        Stop-Luardex
    }
}

$rows = @(Import-Csv -LiteralPath $csv)
if ($rows.Count -ne $Turns) { throw "Expected $Turns samples, found $($rows.Count)." }
$times = @($rows | ForEach-Object { [long]$_.transitionUs } | Sort-Object)
[pscustomobject]@{
    samples = $csv
    turns = $rows.Count
    p50Ms = $times[[math]::Ceiling($Turns * 0.50) - 1] / 1000
    p95Ms = $times[[math]::Ceiling($Turns * 0.95) - 1] / 1000
    maxMs = $times[-1] / 1000
    firstPrivateMiB = [math]::Round([long]$rows[0].privateBytes / 1MB, 2)
    lastPrivateMiB = [math]::Round([long]$rows[-1].privateBytes / 1MB, 2)
}
