param(
    [Parameter(Mandatory)][Alias('Alpha2')][string]$Baseline,
    [Parameter(Mandatory)][Alias('Alpha3')][string]$Candidate,
    [Parameter(Mandatory)][string]$Video,
    [ValidatePattern('^[a-zA-Z0-9.]+$')][string]$BaselineLabel='alpha2',
    [ValidatePattern('^[a-zA-Z0-9.]+$')][string]$CandidateLabel='alpha3',
    [string[]]$Versions,
    [string]$RecoveryBinary,
    [ValidateSet('idle','h264')][string[]]$Conditions=@('idle','h264'),
    [int]$Warmup=15,
    [int]$Seconds=120,
    [string]$Destination=(Join-Path $PSScriptRoot '..\work\alpha3-perf')
)
$ErrorActionPreference='Stop'
if($BaselineLabel -eq $CandidateLabel){throw 'Use two distinct release labels.'}
if(!$Versions){$Versions=@($BaselineLabel,$CandidateLabel)}
$binaries=@{}
$binaries[$BaselineLabel]=(Resolve-Path -LiteralPath $Baseline).Path
$binaries[$CandidateLabel]=(Resolve-Path -LiteralPath $Candidate).Path
$sharedRestore=if($RecoveryBinary){(Resolve-Path -LiteralPath $RecoveryBinary).Path}
foreach($version in $Versions){
    if(!$binaries.ContainsKey($version)){throw "Unknown version label: $version"}
}
$videoPath=(Resolve-Path -LiteralPath $Video).Path
$destinationPath=(New-Item -ItemType Directory -Path $Destination -Force).FullName
$log=Join-Path $env:LOCALAPPDATA 'DesktopExtension\diagnostics.log'
if(Get-Process Luardex,DesktopExtension,DesktopExtension-0.* -ErrorAction SilentlyContinue){throw 'Close the existing instance before measuring.'}

foreach($condition in $Conditions){
    foreach($version in $Versions){
        $exe=$binaries[$version]
        $restoreExe=if($sharedRestore){$sharedRestore}else{$exe}
        $scenario="$version-$condition"
        $previous=if(Test-Path -LiteralPath $log){@(Get-Content -LiteralPath $log -Encoding utf8).Count}else{0}
        $app=$null
        try {
            $arguments=if($condition -eq 'h264'){@('--video',('"'+$videoPath+'"'))}else{@()}
            if($arguments.Count){
                $app=Start-Process -FilePath $exe -ArgumentList $arguments -PassThru
            }else{
                $app=Start-Process -FilePath $exe -PassThru
            }
            Start-Sleep -Seconds 3
            $restore=Start-Process -FilePath $restoreExe -ArgumentList '--restore-windows' -Wait -PassThru -WindowStyle Hidden
            if($restore.ExitCode -ne 0){throw 'Taskbar recovery command failed.'}
            & (Join-Path $PSScriptRoot 'Measure.ps1') -Scenario $scenario -Warmup $Warmup -Seconds $Seconds -Destination $destinationPath
            if($app.HasExited){throw 'The application exited during measurement.'}
        } finally {
            if($app -and !$app.HasExited){
                Start-Process -FilePath $exe -ArgumentList '--exit' -Wait -WindowStyle Hidden
                $app.WaitForExit(6000) | Out-Null
            }
            Start-Process -FilePath $restoreExe -ArgumentList '--restore-windows' -Wait -WindowStyle Hidden
            Get-Content -LiteralPath $log -Encoding utf8 | Select-Object -Skip $previous |
                Where-Object {$_ -match 'Capsule settled|Wallpaper|input ready|Taskbar|DWM public backdrop|Glass|Display |GSMTC|Dock'} |
                Set-Content -LiteralPath (Join-Path $destinationPath ($scenario+'-runtime.log')) -Encoding utf8
        }
    }
}
