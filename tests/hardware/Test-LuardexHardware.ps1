# Checks that the helpers refuse what they should. Starts and stops nothing, so it can run beside a working Luardex.
$ErrorActionPreference = 'Stop'
$module = Import-Module (Join-Path $PSScriptRoot 'LuardexHardware.psm1') -Force -PassThru
$folder = Join-Path ([IO.Path]::GetTempPath()) ('luardex-hardware-' + [guid]::NewGuid())
New-Item -ItemType Directory -Path $folder | Out-Null
$failed = 0
function Check([string]$Name, [bool]$Good) { if (-not $Good) { $script:failed++ }; '{0}  {1}' -f $(if ($Good) { 'ok  ' } else { 'FAIL' }), $Name }
function Refuses([string]$Name, [scriptblock]$Do, [string]$Because) {
    try { & $Do | Out-Null; Check $Name $false } catch { Check "$Name ($($_.Exception.Message))" ($_.Exception.Message -like "*$Because*") }
}
try {
    Refuses 'nothing works before a run is started' { Get-LuardexWindow } 'Initialize-HardwareRun'
    $program = Join-Path $folder 'Luardex.exe'
    Set-Content -LiteralPath $program -Value 'not a program'
    # A run without its checks: no process has this path, so nothing may be found.
    & $module { param($app, $evidence) $script:run = [pscustomobject]@{ app = $app; commit = '0000000'; evidence = $evidence
        log = Join-Path $evidence 'none.log'; windows11 = $false } } $program $folder
    $about = Get-HardwareEnvironment
    Check "displays are read ($(@($about.displays).Count))" (@($about.displays).Count -gt 0 -and $about.displays[0].scale -ge 100)
    Check 'the environment names no user and no computer' (($about | ConvertTo-Json -Depth 6) -notmatch [regex]::Escape($env:USERNAME) -and
        ($about | ConvertTo-Json -Depth 6) -notmatch [regex]::Escape($env:COMPUTERNAME))
    Check 'windows of another copy are not taken for this one' ((Get-LuardexWindow).Count -eq 0)
    Refuses 'a hard stop without a process' { Stop-LuardexHard } 'No process'
    Refuses 'measuring without a process' { Measure-LuardexIdle -Seconds 10 } 'not running'
    Refuses 'objects without a process' { Get-LuardexObjects } 'Expected one'
    Refuses 'a missing log' { Get-LuardexLog 'anything' } ''
    Refuses 'a pass on another Windows' { Write-HardwareResult -Id HW-A01 -Result pass -Attempts 3/3 -Seen x } 'not a pass'
    & $module { $script:run.windows11 = $true }
    Refuses 'a pass without evidence' { Write-HardwareResult -Id HW-A01 -Result pass -Attempts 3/3 -Seen x } 'needs evidence'
    Refuses 'evidence that is not there' { Write-HardwareResult -Id HW-A01 -Result fail -Attempts 0/3 -Seen x -Evidence none.png } 'No such evidence'
    Refuses 'a pass that failed once' { Write-HardwareResult -Id HW-A01 -Result pass -Attempts 2/3 -Seen x -Evidence Luardex.exe } 'every time'
    Refuses 'attempts that cannot be' { Write-HardwareResult -Id HW-A01 -Result fail -Attempts 4/3 -Seen x } 'Attempts'
    Write-HardwareResult -Id HW-A01 -Result pass -Attempts 3/3 -Seen 'a | b' -Evidence Luardex.exe
    $instructions = Join-Path $folder 'items.md'
    Set-Content -LiteralPath $instructions -Encoding UTF8 -Value '### HW-A01 First', '### HW-A02 Second'
    $report = Get-Content -LiteralPath (Export-HardwareReport $instructions) -Encoding UTF8
    Check 'the report keeps an item without a record as not done' ($report.Count -eq 4 -and $report[2] -like '| HW-A01*3/3*a / b*' -and $report[3] -like '| HW-A02 Second | *| - | - | - |')
    Write-HardwareResult -Id HW-A02 -Result blocked -Attempts 0/1 -Seen "in $env:USERPROFILE"
    Refuses 'a report with a private folder' { Export-HardwareReport $instructions } 'user, computer or folder'
    Set-Content -LiteralPath $instructions -Value 'nothing'
    Refuses 'instructions without items' { Export-HardwareReport $instructions } 'no items'
    Check 'the taskbar is read' ((Get-TaskbarState).taskbars -gt 0)
} finally { Remove-Item -LiteralPath $folder -Recurse -Force }
if ($failed) { throw "$failed check(s) failed." }
'all passed'
