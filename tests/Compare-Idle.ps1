# Compares the idle memory and CPU of two builds. Other work on the computer changes the numbers, so the
# builds take turns (A B B A ...) and are compared pair by pair.
param(
    [Parameter(Mandatory)][string]$Baseline,
    [Parameter(Mandatory)][string]$Candidate,
    [ValidateRange(1,50)][int]$Pairs=8,
    [ValidateRange(5,600)][int]$Warmup=20,
    [ValidateRange(10,3600)][int]$Seconds=30,
    [ValidateRange(1,100)][int]$QuietBelow=40,
    [ValidateRange(0,240)][int]$QuietWaitMinutes=60,
    [string[]]$Arguments=@('--dev-profile','--keep-taskbar'),
    [string]$Destination=(Join-Path $PSScriptRoot '..\work\compare-idle')
)
$ErrorActionPreference='Stop'
if($Arguments -notcontains '--dev-profile'){throw 'Use the development profile, so that nothing of the installed app is touched.'}
New-Item -ItemType Directory -Force $Destination|Out-Null
$root=(Resolve-Path $Destination).Path
# Folders of the same shape: the path of the program is part of what it works with.
$programs=@{}
foreach($side in @(@('a',$Baseline),@('b',$Candidate))){
    $folder=Join-Path $root $side[0]
    New-Item -ItemType Directory -Force $folder|Out-Null
    $programs[$side[0]]=Join-Path $folder 'Luardex.exe'
    Copy-Item -LiteralPath $side[1] -Destination $programs[$side[0]] -Force
}
# Builds and tests of others end sooner or later. A number taken beside them says little about the CPU.
function Wait-Quiet{
    $until=[DateTime]::Now.AddMinutes($QuietWaitMinutes);$quiet=0
    while($quiet -lt 5){
        $load=(Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime
        $busy=$load -ge $QuietBelow -or (Get-Process Luardex -ErrorAction SilentlyContinue)
        if($busy){$quiet=0}else{++$quiet}
        if([DateTime]::Now -gt $until){throw 'The computer did not become quiet in time.'}
        Start-Sleep -Seconds 1
    }
}
function Measure-Side([string]$side,[int]$pair){
    Wait-Quiet
    $app=Start-Process -FilePath $programs[$side] -ArgumentList $Arguments -PassThru
    try{
        Start-Sleep -Seconds $Warmup
        $family={@(Get-Process Luardex -ErrorAction SilentlyContinue)}
        $sum={param($list)($list|ForEach-Object{$_.TotalProcessorTime.TotalMilliseconds}|Measure-Object -Sum).Sum}
        $first=&$family
        $cpu=&$sum $first
        $watch=[Diagnostics.Stopwatch]::StartNew()
        $memory=@();$load=@()
        while($watch.Elapsed.TotalSeconds -lt $Seconds){
            Start-Sleep -Seconds 5
            $memory+=(Get-CimInstance Win32_PerfRawData_PerfProc_Process -Filter "Name like 'Luardex%'"|Measure-Object WorkingSetPrivate -Sum).Sum/1MB
            $load+=(Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'").PercentProcessorTime
        }
        $last=&$family
        $elapsed=$watch.Elapsed.TotalMilliseconds
        if($app.HasExited -or $first.Count -ne $last.Count){throw "The app of side $side ended or its processes changed."}
        $app.Refresh()
        [pscustomobject]@{
            pair=$pair;side=$side;processes=$last.Count
            private_ws_mb=[Math]::Round(($memory|Measure-Object -Average).Average,2)
            cpu_pct=[Math]::Round(((&$sum $last)-$cpu)/$elapsed/[Environment]::ProcessorCount*100,4)
            handles=$app.HandleCount;threads=$app.Threads.Count
            other_load_pct=[Math]::Round(($load|Measure-Object -Average).Average,1)
        }
    }finally{
        if(!$app.HasExited){
            Start-Process -FilePath $programs[$side] -ArgumentList '--dev-profile','--exit' -Wait -WindowStyle Hidden
            if(!$app.WaitForExit(8000)){throw 'The app did not end.'}
        }
    }
}
$rows=@()
foreach($pair in 1..$Pairs){
    $order=if($pair%2){'a','b'}else{'b','a'}
    foreach($side in $order){$row=Measure-Side $side $pair;$rows+=$row;$row|Format-Table -HideTableHeaders|Out-String|ForEach-Object Trim}
}
$rows|Export-Csv -NoTypeInformation -Encoding utf8 (Join-Path $root 'rows.csv')
$median={param($values)$s=@($values|Sort-Object);$n=$s.Count;if($n%2){$s[($n-1)/2]}else{($s[$n/2-1]+$s[$n/2])/2}}
foreach($value in 'private_ws_mb','cpu_pct','handles','threads'){
    $a=@($rows|Where-Object side -eq 'a'|Sort-Object pair|ForEach-Object $value)
    $b=@($rows|Where-Object side -eq 'b'|Sort-Object pair|ForEach-Object $value)
    $higher=0;for($i=0;$i -lt $a.Count;++$i){if($b[$i] -gt $a[$i]){++$higher}}
    [pscustomobject]@{value=$value;baseline_median=&$median $a;candidate_median=&$median $b;candidate_higher="$higher / $($a.Count)"}
}
