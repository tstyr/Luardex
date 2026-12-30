# Checks that the helpers refuse what they should. Starts no Luardex: a harmless program under its name stands in, so
# this can run beside a working Luardex.
$ErrorActionPreference = 'Stop'
$module = Import-Module (Join-Path $PSScriptRoot 'LuardexHardware.psm1') -Force -PassThru
$folder = Join-Path ([IO.Path]::GetTempPath()) ('luardex-hardware-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $folder | Out-Null
$failed = 0
function Check([string]$Name, [bool]$Good) { if (-not $Good) { $script:failed++ }; '{0}  {1}' -f $(if ($Good) { 'ok  ' } else { 'FAIL' }), $Name }
function Refuses([string]$Name, [scriptblock]$Do, [string]$Because) {
    try { & $Do | Out-Null; Check $Name $false } catch { Check "$Name ($($_.Exception.Message))" ($_.Exception.Message -like "*$Because*") }
}
$stand = $other = $null
try {
    Refuses 'nothing works before a run is started' { Get-LuardexWindow } 'Initialize-HardwareRun'
    $program = Join-Path $folder 'Luardex.exe'
    Copy-Item -LiteralPath "$env:SystemRoot\System32\PING.EXE" -Destination $program
    # Another copy under the same name in another folder, as a Luardex somebody is using.
    New-Item -ItemType Directory -Path (Join-Path $folder 'other') | Out-Null
    Copy-Item -LiteralPath $program -Destination (Join-Path $folder 'other\Luardex.exe')
    $other = Start-Process -FilePath (Join-Path $folder 'other\Luardex.exe') -ArgumentList '-n', '100', '127.0.0.1' -WindowStyle Hidden -PassThru
    # A run without its checks, as they need Windows 11 and no other copy.
    & $module { param($app, $evidence) $script:run = [pscustomobject]@{ app = $app; commit = '0000000'; evidence = $evidence
        since = (Get-Date).AddMinutes(-1); logs = $evidence; counts = $false } } $program $folder

    $about = Get-HardwareEnvironment
    Check "displays are read ($(@($about.displays).Count))" (@($about.displays).Count -gt 0 -and $about.displays[0].scale -ge 100)
    $json = $about | ConvertTo-Json -Depth 6
    Check 'the environment names no user and no computer' ($json -notmatch [regex]::Escape($env:USERNAME) -and $json -notmatch [regex]::Escape($env:COMPUTERNAME))
    Add-Type -AssemblyName System.Windows.Forms
    Check 'remote desktop is recognized' ($about.remote -eq [Windows.Forms.SystemInformation]::TerminalServerSession)

    Check 'windows of another copy are not taken for this one' (@(Get-LuardexWindow).Count -eq 0)
    Refuses 'a window class the program does not have' { Get-LuardexWindow -Class DeskWidget } 'Class'
    # A class is registered under a name in a constant or in place; a property name does not count.
    $source = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot '../../src') -Recurse -File | Where-Object Extension -in '.cpp', '.h' | ForEach-Object { [IO.File]::ReadAllText($_.FullName) }) -join "`n"
    $classes = @([regex]::Matches($source, '(?:\w*[cC]lass(?:\[\])?|lpszClassName)\s*=\s*L"DesktopExtension\.(\w+)"') | ForEach-Object { $_.Groups[1].Value })
    $allowed = @((Get-Command Get-LuardexWindow).Parameters['Class'].Attributes | Where-Object { $_ -is [Management.Automation.ValidateSetAttribute] } | ForEach-Object ValidValues | Where-Object { $_ })
    $missing = @($allowed | Where-Object { $_ -notin $classes })
    Check "every window class is in the source ($($allowed.Count) checked$(if ($missing) { ', missing ' + ($missing -join ' ') }))" ($allowed.Count -gt 0 -and -not $missing.Count)
    Refuses 'ending a copy that has already ended' { Stop-Luardex } 'ended by itself'
    Refuses 'a hard stop without a process' { Stop-LuardexHard } 'No process'
    Refuses 'opening a page without a running copy' { Open-LuardexRoute 'control' } 'not running'
    Refuses 'measuring without a process' { Measure-LuardexIdle -Seconds 10 } 'not running'
    Refuses 'objects without a process' { Get-LuardexObjects } 'Expected one'

    $stand = Start-Process -FilePath $program -ArgumentList '-n', '60', '127.0.0.1' -WindowStyle Hidden -PassThru
    Check 'the process under test is found by its path' (@(Get-LuardexProcess).Count -eq 1 -and @(Get-LuardexProcess)[0].Id -eq $stand.Id)
    Refuses 'a second start' { Start-Luardex } 'already running'
    Refuses 'opening a page without a top bar' { Open-LuardexRoute 'control' } 'not running'
    Check 'a hard stop ends only the program under test' ((Stop-LuardexHard) -eq 1 -and $stand.WaitForExit(5000))
    Check 'a copy in another folder was left alone' (-not $other.HasExited)
    Refuses 'a start that ends at once' { Start-Luardex } 'ended at once'

    Check 'the taskbar is read' ((Get-TaskbarState).taskbars -gt 0)
    $one = [pscustomobject]@{ taskbars = 2; visible = 1 }
    Check 'one taskbar of two is neither shown nor hidden' (-not (Test-Taskbar $one $true) -and -not (Test-Taskbar $one $false))
    Check 'two of two are shown and none is hidden' ((Test-Taskbar ([pscustomobject]@{ taskbars = 2; visible = 2 }) $true) -and
        (Test-Taskbar ([pscustomobject]@{ taskbars = 2; visible = 0 }) $false) -and -not (Test-Taskbar ([pscustomobject]@{ taskbars = 0; visible = 0 }) $true))

    & $module { $script:run.since = [datetime]'2026-01-02 10:00:00' }
    Refuses 'a missing log' { Get-LuardexLog 'Input answered' } 'has no'
    Set-Content -LiteralPath (Join-Path $folder 'diagnostics.log') -Encoding UTF8 -Value '2026-01-02 09:59:59.999 [1] Input answered 1 ms'
    Refuses 'a line of an earlier run' { Get-LuardexLog 'Input answered' } 'has no'
    Refuses 'keeping an empty log' { Save-LuardexLog 'HW-A01' } 'nothing since'
    Set-Content -LiteralPath (Join-Path $folder 'diagnostics.previous.log') -Encoding UTF8 -Value "2026-01-02 10:00:01.000 [1] Input answered 2 ms for $env:USERNAME"
    Check 'a line that moved to the previous log is found' (@(Get-LuardexLog 'Input answered').Count -eq 1)
    Save-LuardexLog 'HW-A01' | Out-Null
    Check 'a kept log names no user' ((Get-Content -LiteralPath (Join-Path $folder 'HW-A01.log') -Raw -Encoding UTF8) -match 'for \*\*\*')

    $trace = @(
        '2026-01-02 10:00:02.000 [1] CapsuleTrace,start,1000'
        'CapsuleTrace,frame,1.0,0.1,0.2,0.3'
        'CapsuleTrace,frame,6.0,0.1,0.2,0.3'
        'CapsuleTrace,end,1007,ok,2,2,capsule'
    )
    Set-Content -LiteralPath (Join-Path $folder 'diagnostics.previous.log') -Encoding UTF8 -Value (@(
        '2026-01-02 09:59:59.999 [1] Earlier run'
        'An earlier continuation'
    ) + $trace)
    Set-Content -LiteralPath (Join-Path $folder 'diagnostics.log') -Encoding UTF8 -Value @(
        'A continuation without a record in this file'
        '2026-01-02 10:00:03.000 [1] Current run'
    )
    Save-LuardexLog 'HW-P03' | Out-Null
    $savedTrace = Join-Path $folder 'HW-P03.log'
    $kept = @(Get-Content -LiteralPath $savedTrace -Encoding UTF8)
    Check 'only records in the current run and their continuations are kept' ($kept.Count -eq 5 -and
        $kept[0] -eq $trace[0] -and $kept[3] -eq $trace[3] -and $kept[4] -like '*Current run')
    $traceReport = & (Join-Path $PSScriptRoot '../Read-CapsuleTrace.ps1') -Path $savedTrace
    Check 'a kept capsule trace can still be analyzed' ($traceReport.Samples -eq 2 -and $traceReport.IntervalP95Ms -eq 5)

    Refuses 'a pass that does not count' { Write-HardwareResult -Id HW-A01 -Result pass -Attempts 3/3 -Seen x -Evidence HW-A01.log } 'not a pass'
    & $module { $script:run.counts = $true }
    Refuses 'a pass without evidence' { Write-HardwareResult -Id HW-A01 -Result pass -Attempts 3/3 -Seen x } 'needs evidence'
    Refuses 'evidence that is not there' { Write-HardwareResult -Id HW-A01 -Result fail -Attempts 0/3 -Seen x -Evidence none.png } 'No such evidence'
    Refuses 'a pass that failed once' { Write-HardwareResult -Id HW-A01 -Result pass -Attempts 2/3 -Seen x -Evidence HW-A01.log } 'every time'
    Refuses 'attempts that cannot be' { Write-HardwareResult -Id HW-A01 -Result fail -Attempts 4/3 -Seen x } 'Attempts'
    Write-HardwareResult -Id HW-A01 -Result pass -Attempts 3/3 -Seen 'a | b' -Evidence HW-A01.log
    $instructions = Join-Path $folder 'items.md'
    Set-Content -LiteralPath $instructions -Encoding UTF8 -Value '### HW-A01 First', '### HW-A02 Second'
    $report = @(Get-Content -LiteralPath (Export-HardwareReport $instructions) -Encoding UTF8)
    Check 'the report keeps an item without a record as not done' ($report.Count -eq 4 -and $report[2] -like '| HW-A01*3/3*a / b*0000000 |' -and $report[3] -like '| HW-A02 Second | *| - | - | - | - |')
    Set-Content -LiteralPath $instructions -Encoding UTF8 -Value '| HW-A01 | First | More |', '| HW-R01 | New item | More |'
    $report = @(Get-Content -LiteralPath (Export-HardwareReport $instructions) -Encoding UTF8)
    Check 'the ledger form includes existing and new hardware IDs' ($report.Count -eq 4 -and
        $report[2] -like '| HW-A01 First | *3/3*a / b*0000000 |' -and $report[3] -like '| HW-R01 New item | *| - | - | - | - |')
    Set-Content -LiteralPath $instructions -Encoding UTF8 -Value '### HW-A01 First', '### HW-A02 Second'
    Write-HardwareResult -Id HW-A02 -Result blocked -Attempts 0/1 -Seen "in $env:USERPROFILE"
    Refuses 'a report with a private folder' { Export-HardwareReport $instructions } 'user, computer or folder'
    Set-Content -LiteralPath $instructions -Value 'nothing'
    Refuses 'instructions without items' { Export-HardwareReport $instructions } 'no items'
} finally {
    foreach ($each in $stand, $other) { if ($each -and -not $each.HasExited) { $each.Kill(); $each.WaitForExit() } }
    Remove-Item -LiteralPath $folder -Recurse -Force
}
if ($failed) { throw "$failed check(s) failed." }
'all passed'
