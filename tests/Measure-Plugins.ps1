param(
    [Parameter(Mandatory)][string]$Baseline,
    [Parameter(Mandatory)][string]$Candidate,
    [Parameter(Mandatory)][string]$Fixture,
    [string]$Report = (Join-Path $PSScriptRoot '../work/plugin-performance.json'),
    [ValidateRange(5,120)][int]$Seconds = 12
)

$ErrorActionPreference = 'Stop'
$versions = [ordered]@{
    baseline = (Resolve-Path -LiteralPath $Baseline).Path
    candidate = (Resolve-Path -LiteralPath $Candidate).Path
}
$Fixture = (Resolve-Path -LiteralPath $Fixture).Path
if (Get-Process Luardex,DesktopExtension -ErrorAction SilentlyContinue) { throw 'Close the existing Luardex instance first.' }
$local = [IO.Path]::GetFullPath($env:LOCALAPPDATA)
$profile = Join-Path $local 'DesktopExtension.Dev'
$backup = Join-Path $local ('DesktopExtension.Dev.plugin-benchmark-' + [guid]::NewGuid())
if ((Split-Path -Parent $profile) -ne $local -or (Split-Path -Parent $backup) -ne $local) {
    throw 'Development profile is outside the expected local data directory.'
}
$marker = Join-Path $profile '.luardex-plugin-benchmark'
$original = Test-Path -LiteralPath $profile
if ($original) { Move-Item -LiteralPath $profile -Destination $backup }

$app = $null
$rows = [Collections.Generic.List[object]]::new()
$artifact = [IO.Path]::GetFullPath($Report)
$logical = [Environment]::ProcessorCount

function Stop-TestApp {
    if ($script:app -and !$script:app.HasExited) {
        Start-Process -FilePath $script:exe -ArgumentList '--dev-profile','--exit' -Wait -WindowStyle Hidden
        if (!$script:app.WaitForExit(6000)) {
            Stop-Process -InputObject $script:app
            if (!$script:app.WaitForExit(5000)) { throw 'The test instance could not be stopped.' }
        }
    }
}

try {
    $plugins = Join-Path $profile 'plugins'
    New-Item -ItemType Directory -Force -Path $plugins | Out-Null
    New-Item -ItemType File -Path $marker | Out-Null
    $ids = @(1..8 | ForEach-Object { "test.benchmark.plugin$_" })
    foreach ($id in $ids) {
        $folder = Join-Path $plugins $id
        New-Item -ItemType Directory -Path $folder | Out-Null
        Copy-Item -LiteralPath $Fixture -Destination (Join-Path $folder 'PluginBenchFixture.exe')
        [ordered]@{manifestVersion=1;apiVersion=0;id=$id;name=$id;version='1.0.0';entry='PluginBenchFixture.exe';contributes=@('topbar')} |
            ConvertTo-Json -Compress | Set-Content -LiteralPath (Join-Path $folder 'plugin.json') -Encoding ascii
    }
    foreach ($case in 'idle','update','fault') {
        foreach ($count in 0,1,4,8) {
            if ($case -ne 'idle' -and $count -eq 0) { continue }
            $configured = @($ids | Select-Object -First $count)
            for ($index = 0; $index -lt $configured.Count; $index++) {
                $mode = if ($case -eq 'update') { 'updating' } elseif ($case -eq 'fault' -and $index -eq 0) { 'render-error' } else { 'counting' }
                $mode | Set-Content -LiteralPath (Join-Path $plugins "$($configured[$index])/mode.txt") -Encoding ascii
            }
            [ordered]@{
                hideTaskbar=$false; reserveTop=$false; systemTheme=$false; light=$false; pins=@()
                modules=@(1); showTrayApps=$false; reduceMotion=$true; enabledPlugins=$configured
            } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $profile 'settings.json') -Encoding ascii
            foreach ($version in $versions.Keys) {
                $exe = $versions[$version]
                $app = Start-Process -FilePath $exe -ArgumentList '--dev-profile','--keep-taskbar' -PassThru -WindowStyle Hidden
                Start-Sleep -Seconds 3
                if ($app.HasExited) { throw "Test instance $version exited during startup." }
                $tree = @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$($app.Id)")
                $children = @($tree | Where-Object { $_.Name -in 'Luardex.exe','PluginBenchFixture.exe' })
                $live = @($children | Where-Object Name -eq 'PluginBenchFixture.exe').Count
                if ($case -ne 'fault' -and $live -ne $count) { throw "Expected $count live fixture processes, found $live." }
                $pids = @($app.Id) + @($children | ForEach-Object { [int]$_.ProcessId })
                $timer = [Diagnostics.Stopwatch]::StartNew()
                $samples = [Collections.Generic.List[object]]::new()
                do {
                    $stats = @(Get-CimInstance Win32_PerfRawData_PerfProc_Process | Where-Object { [int]$_.IDProcess -in $pids })
                    $processes = @(Get-Process -Id $pids -ErrorAction SilentlyContinue)
                    $main = $stats | Where-Object IDProcess -eq $app.Id
                    $mainProcess = $processes | Where-Object Id -eq $app.Id
                    if (!$main -or !$mainProcess) { throw 'Main process disappeared during measurement.' }
                    $samples.Add([pscustomobject]@{
                        stamp=[double]$main.Timestamp_Sys100NS; appCpu=[double]$main.PercentProcessorTime
                        totalCpu=($stats.PercentProcessorTime | Measure-Object -Sum).Sum
                        appPws=[double]$main.WorkingSetPrivate; totalPws=($stats.WorkingSetPrivate | Measure-Object -Sum).Sum
                        appThreads=$mainProcess.Threads.Count; totalThreads=($stats.ThreadCount | Measure-Object -Sum).Sum
                        appHandles=$mainProcess.HandleCount; totalHandles=($stats.HandleCount | Measure-Object -Sum).Sum
                    })
                    if ($timer.Elapsed.TotalSeconds -lt $Seconds) { Start-Sleep -Seconds 1 }
                } while ($timer.Elapsed.TotalSeconds -lt $Seconds -or $samples.Count -lt 2)
                $first=$samples[0]; $last=$samples[$samples.Count-1]
                $span=($last.stamp-$first.stamp)/1e7
                if ($span -le 0) { throw 'Performance counter timestamp did not advance.' }
                $ready = Select-String -LiteralPath (Join-Path $profile 'diagnostics.log') -Pattern "\[$($app.Id)\].*input ready after (\d+) ms" |
                    Select-Object -Last 1
                $row = [pscustomobject]@{
                    version=$version; condition=$case; enabled=$count; liveFixtures=$live; seconds=[Math]::Round($span,2)
                    appPwsMiB=[Math]::Round(($samples.appPws | Measure-Object -Average).Average/1MB,2)
                    totalPwsMiB=[Math]::Round(($samples.totalPws | Measure-Object -Average).Average/1MB,2)
                    appCpuPercent=[Math]::Round(($last.appCpu-$first.appCpu)/($last.stamp-$first.stamp)*100/$logical,4)
                    totalCpuPercent=[Math]::Round(($last.totalCpu-$first.totalCpu)/($last.stamp-$first.stamp)*100/$logical,4)
                    appThreads=$last.appThreads; totalThreads=$last.totalThreads
                    appHandles=$last.appHandles; totalHandles=$last.totalHandles
                    inputReadyMs=if($ready){[int]$ready.Matches[0].Groups[1].Value}else{$null}
                }
                Stop-TestApp
                $app = $null
                foreach ($child in $children) {
                    if (Get-Process -Id $child.ProcessId -ErrorAction SilentlyContinue) { throw 'A managed child remained after exit.' }
                }
                $rows.Add($row)
                $row | ConvertTo-Json -Compress | Write-Output
            }
        }
    }
} finally {
    try { Stop-TestApp } finally {
        if (Test-Path -LiteralPath $marker -PathType Leaf) { Remove-Item -LiteralPath $profile -Recurse -Force }
        if ($original) {
            if (Test-Path -LiteralPath $profile) { throw 'Synthetic profile could not be removed. The original profile is in the benchmark backup directory.' }
            Move-Item -LiteralPath $backup -Destination $profile
        }
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $artifact) | Out-Null
        [ordered]@{
            windows=(Get-CimInstance Win32_OperatingSystem).BuildNumber
            cpu=(Get-CimInstance Win32_Processor | Select-Object -First 1 -ExpandProperty Name)
            logicalProcessors=$logical
            samples=$rows
        } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $artifact -Encoding utf8
    }
}
