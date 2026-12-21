param(
    [ValidateSet('P0','P1','P2','P4','P5')][string[]]$Scenario = @('P0','P1','P2','P4'),
    [int]$Warmup = 60,
    [int]$Seconds = 120
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $root 'work\ninja\Release\Luardex.exe'
$fixture = Join-Path $root 'work\ninja\Release\WindowScenario.exe'
$video = Join-Path $root 'work\m0-h264-1080p30.mp4'
$diag = Join-Path $env:LOCALAPPDATA 'DesktopExtension\diagnostics.log'
$perf = Join-Path $root 'work\perf'
if(Get-Process -Name Luardex,DesktopExtension -ErrorAction SilentlyContinue){
    throw 'Close the running DesktopExtension before starting the measurement matrix.'
}
New-Item -ItemType Directory $perf -Force | Out-Null
foreach($name in $Scenario){
    $initialCount = if(Test-Path -LiteralPath $diag){ @(Get-Content -LiteralPath $diag -Encoding Utf8).Count }else{0}
    $app = $null
    $target = $null
    try {
        if($name -eq 'P1'){ $app = Start-Process -FilePath $exe -PassThru }
        if($name -eq 'P2'){ $app = Start-Process -FilePath $exe -ArgumentList '--soft-material' -PassThru }
        if($name -in @('P4','P5')){
            $app = Start-Process -FilePath $exe -ArgumentList @('--video',('"' + $video + '"'),'--game-executable','WindowScenario.exe') -PassThru
            Start-Sleep -Seconds 4
            $mode=if($name -eq 'P5'){'fullscreen'}else{'plain'}
            $target=Start-Process -FilePath $fixture -ArgumentList $mode -PassThru
        }
        Write-Output "Measuring $name"
        & (Join-Path $PSScriptRoot 'Measure.ps1') -Scenario $name -Warmup $Warmup -Seconds $Seconds
        if($app -and $app.HasExited){ throw "DesktopExtension exited in $name" }
    } finally {
        if($target -and !$target.HasExited){
            $target.CloseMainWindow() | Out-Null
            $target.WaitForExit(3500) | Out-Null
        }
        if($app -and !$app.HasExited){
            Start-Process -FilePath $exe -ArgumentList '--exit' -Wait -WindowStyle Hidden
            $app.WaitForExit(5000) | Out-Null
        }
        if ($app) {
            Start-Process -FilePath $exe -ArgumentList '--restore-windows' -Wait -WindowStyle Hidden
            Get-Content -LiteralPath $diag -Encoding utf8 | Select-Object -Skip $initialCount |
                Set-Content -LiteralPath (Join-Path $perf ($name+'-runtime.log')) -Encoding utf8
        }
    }
    Get-Content -LiteralPath (Join-Path $perf ($name+'-summary.json'))
}
