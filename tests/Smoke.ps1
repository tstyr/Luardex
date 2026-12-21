param([ValidateSet('Taskbar','Topbar','Dropdown','Video')][string]$Case, [string]$BinaryDirectory,
    [switch]$DevelopmentProfile)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
if (!$BinaryDirectory) { $BinaryDirectory = Join-Path $root 'work\ninja\Release' }
$app = Join-Path $BinaryDirectory 'Luardex.exe'
$fixture = Join-Path $BinaryDirectory 'WindowScenario.exe'
$video = Join-Path $root 'work\m0-h264-1080p30.mp4'
$profileArguments = if ($DevelopmentProfile) { @('--dev-profile') } else { @() }
$profileArguments = @($profileArguments | Where-Object { $_ })
$profileDirectory = if ($DevelopmentProfile) { 'DesktopExtension.Dev' } else { 'DesktopExtension' }
$log = Join-Path $env:LOCALAPPDATA "$profileDirectory\diagnostics.log"
$dest = Join-Path $root 'work\smoke'
New-Item -ItemType Directory -Path $dest -Force | Out-Null
$existing = Get-Process Luardex,DesktopExtension,DesktopExtension-0.* -ErrorAction SilentlyContinue
if ($existing) { throw 'DesktopExtension must be closed before the smoke test.' }
$run = $null
$window = $null
$origin = 0
if (Test-Path -LiteralPath $log) { $origin = @(Get-Content -LiteralPath $log -Encoding utf8).Count }
function Invoke-AppCommand([string]$Argument) {
    (Start-Process -FilePath $app -ArgumentList ($profileArguments + $Argument) -Wait -PassThru -WindowStyle Hidden).ExitCode
}
function Start-TestApp([string[]]$Arguments = @()) {
    $options = $profileArguments + $Arguments
    if ($options.Count) { Start-Process -FilePath $app -ArgumentList $options -PassThru }
    else { Start-Process -FilePath $app -PassThru }
}
function Assert-Taskbar([bool]$Visible) {
    $expected = if($Visible){'Taskbar visible'}else{'Taskbar hidden'}
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $probe=Start-Process -FilePath $app -ArgumentList ($profileArguments + '--diagnose') -Wait -PassThru -WindowStyle Hidden
        if($probe.ExitCode -ne 0){throw 'Diagnostic execution failed'}
        $suffix='['+$probe.Id+'] '+$expected
        if(Get-Content -LiteralPath $log -Encoding UTF8 -Tail 16 | Where-Object { $_.EndsWith($suffix) }){return}
        Start-Sleep -Milliseconds 500
    }while($deadline.Elapsed.TotalSeconds -lt 10)
    throw "Expected $expected within 10 seconds"
}
try {
    if($Case -eq 'Taskbar'){
        if((Invoke-AppCommand '--restore-windows') -ne 0) { throw 'Initial explicit recovery failed' }
        Assert-Taskbar $true
        $run = Start-TestApp
        Start-Sleep -Seconds 3
        Assert-Taskbar $false
        if((Invoke-AppCommand '--restore-windows') -ne 0) { throw 'Independent restoration failed' }
        Start-Sleep -Milliseconds 550
        Assert-Taskbar $true
        if((Invoke-AppCommand '--exit') -ne 0){throw 'Normal exit command failed'}
        if (-not $run.WaitForExit(5000)) {throw 'Normal exit failed'}
        $run = Start-TestApp
        Start-Sleep -Seconds 2
        Assert-Taskbar $false
        Stop-Process -Id $run.Id -Force
        Start-Sleep -Seconds 2
        Assert-Taskbar $true
        'PASS: initial hide, restore command, restart, forced owner exit, guard restore'
    } elseif($Case -in @('Topbar','Dropdown')) {
        $arguments = @('--safe-mode','--keep-taskbar')
        if($Case -eq 'Dropdown'){$arguments += @('--weather','Tokyo')}
        $run = Start-TestApp $arguments
        $report = Join-Path $dest 'Topbar-controls.txt'
        $deadline = [Diagnostics.Stopwatch]::StartNew()
        do {
            if($run.HasExited){throw 'DesktopExtension exited before the top-bar check'}
            $probe = Start-Process -FilePath $fixture -ArgumentList @('check-bar-controls',('"' + $report + '"')) -Wait -PassThru -WindowStyle Hidden
            if($probe.ExitCode -eq 0){break}
            Start-Sleep -Milliseconds 250
        }while($deadline.Elapsed.TotalSeconds -lt 8)
        if(Test-Path -LiteralPath $report){Get-Content -LiteralPath $report}
        if($probe.ExitCode -ne 0){throw 'The top bar was not laid out or let clicks through after startup without media'}
        'PASS: controls laid out after startup without media'
        if($Case -eq 'Dropdown'){
            $detailReport = Join-Path $dest 'Dropdown-controls.txt'
            $probe = Start-Process -FilePath $fixture -ArgumentList @('check-dropdown',('"' + $detailReport + '"')) -Wait -PassThru -WindowStyle Hidden
            if(Test-Path -LiteralPath $detailReport){Get-Content -LiteralPath $detailReport}
            if($probe.ExitCode -ne 0){throw 'The dropdown layout or interaction check failed'}
        }
    } else {
        $run = Start-TestApp @('--keep-taskbar','--video',('"' + $video + '"'),'--game-executable','WindowScenario.exe')
        Start-Sleep -Seconds 4
        $window = Start-Process -FilePath $fixture -ArgumentList 'plain' -PassThru
        Start-Sleep -Seconds 4
        $window.CloseMainWindow() | Out-Null; $window.WaitForExit(3500) | Out-Null
        $window = Start-Process -FilePath $fixture -ArgumentList 'maximized' -WindowStyle Maximized -PassThru
        Start-Sleep -Seconds 5
        $window.CloseMainWindow() | Out-Null; $window.WaitForExit(3500) | Out-Null
        $before = @(Get-Content -LiteralPath $log -Encoding utf8 | Select-Object -Skip $origin)
        if(-not ($before -match 'Wallpaper first frame presented')) { throw 'Video did not present' }
        if($before -match 'Wallpaper paused'){throw 'Video paused before fullscreen'}
        $window = Start-Process -FilePath $fixture -ArgumentList 'fullscreen' -PassThru
        Start-Sleep -Seconds 5
        $after = @(Get-Content -LiteralPath $log -Encoding utf8 | Select-Object -Skip $origin)
        if(-not ($after -match 'Wallpaper paused')) { throw 'Video did not pause for configured fullscreen app' }
        $window.CloseMainWindow() | Out-Null; $window.WaitForExit(3500) | Out-Null
        Start-Sleep -Seconds 4
        $lines = @(Get-Content -LiteralPath $log -Encoding utf8 | Select-Object -Skip $origin)
        if(@($lines -match 'Wallpaper playing').Count -lt 2){throw 'Video did not resume'}
        'PASS: normal and maximized play, explicit fullscreen rule pauses, resume'
    }
} finally {
    if($window -and !$window.HasExited) { $window.CloseMainWindow() | Out-Null }
    if($run -and !$run.HasExited) { Invoke-AppCommand '--exit' | Out-Null; $run.WaitForExit(5000) | Out-Null }
    if($Case -in @('Taskbar','Video')){Invoke-AppCommand '--restore-windows' | Out-Null}
    Get-Content -LiteralPath $log -Encoding utf8 | Select-Object -Skip $origin |
        Set-Content -LiteralPath (Join-Path $dest ($Case + '.log')) -Encoding utf8
}
