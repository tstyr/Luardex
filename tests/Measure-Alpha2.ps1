param(
    [string]$BinaryDirectory=(Join-Path $PSScriptRoot '..\work\alpha2-build\Release'),
    [string]$Destination=(Join-Path $PSScriptRoot '..\work\alpha2-perf'),
    [int]$Warmup=20,
    [int]$Seconds=120
)
$ErrorActionPreference='Stop'
$desktop=Join-Path $BinaryDirectory 'Luardex.exe'
$video=Join-Path $PSScriptRoot '..\work\m0-h264-1080p30.mp4'
$log=Join-Path $env:LOCALAPPDATA 'DesktopExtension\diagnostics.log'
if(Get-Process Luardex,DesktopExtension -ErrorAction SilentlyContinue){throw 'Close the existing instance before measuring.'}
foreach($condition in @('alpha2-guard-idle','alpha2-h264')){
    $count=if(Test-Path -LiteralPath $log){@(Get-Content -LiteralPath $log -Encoding utf8).Count}else{0}
    $app=$null
    try {
        if($condition -eq 'alpha2-h264'){
            $resolved=(Resolve-Path -LiteralPath $video).Path
            $app=Start-Process -FilePath $desktop -ArgumentList @('--video',('"' + $resolved + '"')) -PassThru
        } else {
            $app=Start-Process -FilePath $desktop -PassThru
        }
        Start-Sleep -Seconds 3
        $restore=Start-Process -FilePath $desktop -ArgumentList '--restore-windows' -PassThru -Wait -WindowStyle Hidden
        if($restore.ExitCode -ne 0){throw 'Taskbar recovery command failed.'}
        & (Join-Path $PSScriptRoot 'Measure.ps1') -Scenario $condition -Warmup $Warmup -Seconds $Seconds -Destination $Destination
        if($app.HasExited){throw 'The application exited during measurement.'}
    } finally {
        if($app -and !$app.HasExited){
            Start-Process -FilePath $desktop -ArgumentList '--exit' -Wait -WindowStyle Hidden
            $app.WaitForExit(6000) | Out-Null
        }
        Start-Process -FilePath $desktop -ArgumentList '--restore-windows' -Wait -WindowStyle Hidden
        Get-Content -LiteralPath $log -Encoding utf8 | Select-Object -Skip $count |
            Where-Object {$_ -match 'Capsule settled|Wallpaper|input ready|Taskbar|DWM public backdrop|Glass|Display |GSMTC|Dock'} |
            Set-Content -LiteralPath (Join-Path $Destination ($condition+'-runtime.log')) -Encoding utf8
    }
}
