param(
    [Parameter(Mandatory)][string]$Scenario,
    [int]$Warmup = 60,
    [int]$Seconds = 120,
    [int]$Interval = 5,
    [string]$Destination = (Join-Path $PSScriptRoot '..\work\perf')
)
$ErrorActionPreference = 'Stop'
if ($Warmup -lt 0 -or $Seconds -lt 5 -or $Interval -lt 1) { throw 'Invalid sampling interval' }
$created = New-Item -ItemType Directory -Path $Destination -Force
$session = (Get-Process -Id $PID).SessionId
$rows = [Collections.Generic.List[object]]::new()
$gpuRows = [Collections.Generic.List[object]]::new()
Start-Sleep -Seconds $Warmup
$watch = [Diagnostics.Stopwatch]::StartNew()
$last = $null
do {
    $now = $watch.Elapsed.TotalSeconds
    $wallTime = [DateTimeOffset]::Now.ToString('O')
    $names = @{}
    Get-Process -Name Luardex,DesktopExtension,DesktopExtension-0.*,dwm,explorer -ErrorAction SilentlyContinue |
        Where-Object SessionId -eq $session | ForEach-Object {
            $names[[int]$_.Id] = if($_.ProcessName -like 'DesktopExtension-0.*' -or $_.ProcessName -eq 'Luardex'){'DesktopExtension'}else{$_.ProcessName}
        }
    $proc = Get-CimInstance -ClassName Win32_PerfRawData_PerfProc_Process 
    $cpuTotal = Get-CimInstance -ClassName Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'" -ErrorAction SilentlyContinue
    foreach ($counter in $proc) {
        $pidKey = [int]$counter.IDProcess
        if (!$names.ContainsKey($pidKey)) { continue }
        $rows.Add([pscustomobject]@{
            Scenario=$Scenario; ElapsedSeconds=$now; WallTime=$wallTime; Pid=$pidKey; Process=$names[$pidKey]
            CounterTimestamp=[uint64]$counter.Timestamp_Sys100NS; Cpu100ns=[uint64]$counter.PercentProcessorTime
            PrivateWorkingSetBytes=[uint64]$counter.WorkingSetPrivate; PrivateBytes=[uint64]$counter.PrivateBytes
            SystemCPU=$cpuTotal.PercentProcessorTime
        })
    }
    $gpu = Get-CimInstance -ClassName Win32_PerfFormattedData_GPUPerformanceCounters_GPUEngine -ErrorAction SilentlyContinue
    foreach ($engine in $gpu) {
        if($engine.Name -match '^pid_(\d+)_.+engtype_(.+)$' -and $names.ContainsKey([int]$Matches[1])) {
            $gpuRows.Add([pscustomobject]@{Scenario=$Scenario;ElapsedSeconds=$now;Pid=[int]$Matches[1];Process=$names[[int]$Matches[1]];
                Engine=$Matches[2]; Instance=$engine.Name; Utilization=$engine.UtilizationPercentage})
        }
    }
    $last=$now
    $next=[Math]::Min($Seconds,[Math]::Ceiling(($now+0.05)/$Interval)*$Interval)
    $remaining=$next-$watch.Elapsed.TotalSeconds
    if($last -lt $Seconds -and $remaining -gt 0){Start-Sleep -Milliseconds ([int]($remaining*1000))}
} while($last -lt $Seconds)
$rows | Export-Csv -NoTypeInformation -Encoding utf8 -LiteralPath (Join-Path $created.FullName ($Scenario + '-process.csv'))
$gpuRows | Export-Csv -NoTypeInformation -Encoding utf8 -LiteralPath (Join-Path $created.FullName ($Scenario + '-gpu.csv'))
$rows | Group-Object Process,Pid | ForEach-Object {
    $group=$_.Group
    $first=$group[0];$end=$group[-1]
    $span=([double]$end.CounterTimestamp-[double]$first.CounterTimestamp)/10000000
    $cpuMs=if($span -gt 0){([double]$end.Cpu100ns-[double]$first.Cpu100ns)/10000/$span}else{0}
    [pscustomobject]@{
        scenario=$Scenario;process=$first.Process;pid=$first.Pid;samples=$group.Count;seconds=[Math]::Round($span,2)
        cpu_ms_per_s=[Math]::Round($cpuMs,3);normalized_cpu_pct=[Math]::Round($cpuMs/10/[Environment]::ProcessorCount,4)
        private_ws_mean_bytes=[Math]::Round(($group.PrivateWorkingSetBytes|Measure-Object -Average).Average)
        private_ws_peak_bytes=($group.PrivateWorkingSetBytes|Measure-Object -Maximum).Maximum
        private_bytes_mean=[Math]::Round(($group.PrivateBytes|Measure-Object -Average).Average)
    }
} | ConvertTo-Json -AsArray | Set-Content -Encoding utf8 -LiteralPath (Join-Path $created.FullName ($Scenario + '-summary.json'))

