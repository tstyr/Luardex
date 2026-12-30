# Helpers for docs/testing/CODEX_REAL_HARDWARE_VALIDATION.md. They start and read Luardex and keep a record; they
# send no input and take no pictures. Whatever they look for and do not find is an error, never a pass.
$ErrorActionPreference = 'Stop'
$script:run = $null

if (-not ('LuardexHardware.Native' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
namespace LuardexHardware {
    public struct Rect { public int Left, Top, Right, Bottom; }
    public class Window { public IntPtr Handle; public string Class; public string Title; public uint ProcessId;
        public bool Visible; public int Left, Top, Width, Height; public uint Dpi; }
    public class Display { public string Device; public bool Primary; public int Left, Top, Width, Height;
        public int WorkLeft, WorkTop, WorkWidth, WorkHeight; public uint Dpi; public int Hz; }
    public static class Native {
        delegate bool WindowProc(IntPtr window, IntPtr context);
        delegate bool MonitorProc(IntPtr monitor, IntPtr dc, IntPtr rect, IntPtr context);
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct MonitorInfo { public int Size; public Rect Area;
            public Rect Work; public uint Flags; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Device; }
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Mode {
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Device; public ushort Spec, Driver, Size, Extra;
            public uint Fields; public int X, Y; public uint Orientation, FixedOutput; public short Color, Duplex, YResolution,
            TrueType, Collate; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Form; public ushort LogPixels;
            public uint Bits, Width, Height, Flags, Frequency; public uint I1, I2, I3, I4, I5, I6, I7, I8; }
        [StructLayout(LayoutKind.Sequential)] struct BarData { public int Size; public IntPtr Window; public uint Message, Edge;
            public Rect Area; public IntPtr Param; }
        [DllImport("user32.dll")] static extern bool EnumWindows(WindowProc proc, IntPtr context);
        [DllImport("user32.dll")] static extern bool EnumDisplayMonitors(IntPtr dc, IntPtr clip, MonitorProc proc, IntPtr context);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool GetMonitorInfoW(IntPtr monitor, ref MonitorInfo info);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDisplaySettingsW(string device, int mode, ref Mode result);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr window, StringBuilder text, int size);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr window, StringBuilder text, int size);
        [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
        [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
        [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window, out Rect rect);
        [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr window);
        [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr window, string name);
        [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
        [DllImport("user32.dll")] static extern uint GetGuiResources(IntPtr process, uint kind);
        [DllImport("shcore.dll")] static extern int GetDpiForMonitor(IntPtr monitor, int kind, out uint x, out uint y);
        [DllImport("shell32.dll")] static extern IntPtr SHAppBarMessage(uint message, ref BarData data);
        static readonly IntPtr perMonitor = new IntPtr(-4);
        public static bool HasForeground() { return GetForegroundWindow() != IntPtr.Zero; }
        public static bool IsRemote() { return GetSystemMetrics(0x1000) != 0; }
        public static bool UsesDevelopmentProfile(IntPtr window) { return GetPropW(window, "DesktopExtension.DevelopmentProfile") != IntPtr.Zero; }
        public static uint GuiObjects(IntPtr process, uint kind) { return GetGuiResources(process, kind); }
        public static bool TaskbarAutoHides() {
            var data = new BarData(); data.Size = Marshal.SizeOf(typeof(BarData));
            return (SHAppBarMessage(4, ref data).ToInt64() & 1) != 0;
        }
        public static List<Window> Windows(string prefix) {
            var found = new List<Window>(); var before = SetThreadDpiAwarenessContext(perMonitor);
            try { EnumWindows((window, context) => {
                var name = new StringBuilder(256); GetClassNameW(window, name, name.Capacity);
                if (!name.ToString().StartsWith(prefix, StringComparison.Ordinal)) return true;
                var title = new StringBuilder(256); GetWindowTextW(window, title, title.Capacity);
                Rect box; uint process; GetWindowRect(window, out box); GetWindowThreadProcessId(window, out process);
                found.Add(new Window { Handle = window, Class = name.ToString(), Title = title.ToString(), ProcessId = process,
                    Visible = IsWindowVisible(window), Left = box.Left, Top = box.Top, Width = box.Right - box.Left,
                    Height = box.Bottom - box.Top, Dpi = GetDpiForWindow(window) });
                return true; }, IntPtr.Zero); } finally { SetThreadDpiAwarenessContext(before); }
            return found;
        }
        public static List<Display> Displays() {
            var found = new List<Display>(); var before = SetThreadDpiAwarenessContext(perMonitor);
            try { EnumDisplayMonitors(IntPtr.Zero, IntPtr.Zero, (monitor, dc, rect, context) => {
                var info = new MonitorInfo(); info.Size = Marshal.SizeOf(typeof(MonitorInfo)); GetMonitorInfoW(monitor, ref info);
                var mode = new Mode(); mode.Size = (ushort)Marshal.SizeOf(typeof(Mode)); EnumDisplaySettingsW(info.Device, -1, ref mode);
                uint x = 0, y; GetDpiForMonitor(monitor, 0, out x, out y);
                found.Add(new Display { Device = info.Device, Primary = (info.Flags & 1) != 0, Left = info.Area.Left, Top = info.Area.Top,
                    Width = info.Area.Right - info.Area.Left, Height = info.Area.Bottom - info.Area.Top, WorkLeft = info.Work.Left,
                    WorkTop = info.Work.Top, WorkWidth = info.Work.Right - info.Work.Left, WorkHeight = info.Work.Bottom - info.Work.Top,
                    Dpi = x, Hz = (int)mode.Frequency });
                return true; }, IntPtr.Zero); } finally { SetThreadDpiAwarenessContext(before); }
            return found;
        }
    }
}
'@
}

function Get-Run { if (-not $script:run) { throw 'Run Initialize-HardwareRun first.' }; $script:run }

# The system and the displays. No user, computer, network or device names.
function Get-HardwareEnvironment {
    $system = Get-CimInstance Win32_OperatingSystem
    $version = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
    $displays = @([LuardexHardware.Native]::Displays())
    if (-not $displays.Count) { throw 'No display was found. This needs an interactive desktop.' }
    [pscustomobject]@{
        windows = $system.Caption; release = $version.DisplayVersion; build = '{0}.{1}' -f $version.CurrentBuild, $version.UBR
        windows11 = $system.ProductType -eq 1 -and [int]$version.CurrentBuild -ge 22000
        cpu = (Get-CimInstance Win32_Processor | Select-Object -First 1).Name.Trim()
        logicalProcessors = [Environment]::ProcessorCount
        gpu = @(Get-CimInstance Win32_VideoController | ForEach-Object Name)
        memoryGiB = [math]::Round($system.TotalVisibleMemorySize / 1MB, 1)
        battery = [bool](Get-CimInstance Win32_Battery)
        remote = [LuardexHardware.Native]::IsRemote()
        lightApps = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize' -ErrorAction SilentlyContinue).AppsUseLightTheme -ne 0
        displays = @($displays | ForEach-Object { [pscustomobject]@{ primary = $_.Primary; size = '{0}x{1}' -f $_.Width, $_.Height
            scale = [math]::Round($_.Dpi * 100 / 96); hz = $_.Hz; at = '{0},{1}' -f $_.Left, $_.Top } })
    }
}

# Checks where this runs and starts a record. Commit: the main commit the program was built from. Evidence: an earlier
# folder to go on with. Attach: go on with the copy that already runs, such as after signing in again.
function Initialize-HardwareRun {
    param([Parameter(Mandatory)][string]$App, [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{7,40}$')][string]$Commit,
        [string]$Evidence, [switch]$Attach, [switch]$AllowOtherWindows)
    $program = (Resolve-Path -LiteralPath $App).Path
    if ((Get-Process -Id $PID).SessionId -eq 0) { throw 'This is session 0 (for example SSH). Use the signed-in desktop.' }
    if (-not [LuardexHardware.Native]::HasForeground()) { throw 'No window is in front: the desktop is locked or disconnected.' }
    $others = @(Get-Process -Name Luardex, DesktopExtension -ErrorAction SilentlyContinue)
    if ($Attach) {
        if (-not $others.Count) { throw 'Nothing to attach to: Luardex is not running.' }
        if (@($others | Where-Object { $_.Path -ne $program }).Count) { throw 'Another copy of Luardex is running.' }
        $bars = @([LuardexHardware.Native]::Windows('DesktopExtension.Bar'))
        if (-not $bars.Count -or -not [LuardexHardware.Native]::UsesDevelopmentProfile($bars[0].Handle)) { throw 'The running copy does not use the development profile.' }
    } elseif ($others.Count) { throw 'Luardex is running. Ask its user, close it from its menu, and start again.' }
    $about = Get-HardwareEnvironment
    if (-not $about.windows11 -and -not $AllowOtherWindows) { throw "Not Windows 11: $($about.windows). Results would not count." }
    if (-not $Evidence) { $Evidence = Join-Path (Get-Location) ('work/hardware/{0:yyyyMMdd-HHmmss}-{1}' -f (Get-Date), $Commit.Substring(0, 7)) }
    New-Item -ItemType Directory -Force -Path $Evidence | Out-Null
    $since = if ($Attach) { ($others | Sort-Object StartTime | Select-Object -First 1).StartTime } else { Get-Date }
    $script:run = [pscustomobject]@{ app = $program; commit = $Commit; evidence = (Resolve-Path -LiteralPath $Evidence).Path; since = $since
        logs = Join-Path $env:LOCALAPPDATA 'DesktopExtension.Dev'; counts = $about.windows11 -and -not $about.remote }
    [pscustomobject]@{ commit = $Commit; program = (Get-FileHash -LiteralPath $program -Algorithm SHA256).Hash.ToLowerInvariant()
        version = (Get-Item -LiteralPath $program).VersionInfo.FileVersion; started = (Get-Date).ToString('s'); environment = $about } |
        ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $script:run.evidence ('environment-{0:yyyyMMdd-HHmmss}.json' -f (Get-Date))) -Encoding UTF8
    $script:run.evidence
}

# Runs a command of Luardex with the development profile and gives its exit code.
function Invoke-Luardex {
    param([Parameter(Mandatory)][string[]]$Arguments)
    (Start-Process -FilePath (Get-Run).app -ArgumentList (@('--dev-profile') + $Arguments) -Wait -PassThru).ExitCode
}

# Processes of the program under test, without its guard unless -All.
function Get-LuardexProcess {
    param([switch]$All)
    $app = (Get-Run).app
    @(Get-CimInstance Win32_Process -Filter "Name='Luardex.exe'" | Where-Object {
        $_.ExecutablePath -eq $app -and ($All -or $_.CommandLine -notlike '*--guard*') } | ForEach-Object { Get-Process -Id $_.ProcessId -ErrorAction SilentlyContinue })
}

# Windows of the program under test. Class is what follows "DesktopExtension."; a name the program does not use is an
# error, as finding nothing would look like no change. Widget is a built-in one, PluginWidget one of a plugin.
function Get-LuardexWindow {
    param([ValidateSet('', 'Bar', 'Dock', 'DockIndicator', 'Dropdown', 'Panel', 'PluginWidget', 'Preview', 'Reserve', 'Video', 'Widget', 'WidgetGuide', 'WidgetToolbar')][string]$Class = '',
        [switch]$Visible)
    $ids = @(Get-LuardexProcess | ForEach-Object Id)
    @([LuardexHardware.Native]::Windows('DesktopExtension.') | Where-Object {
        $_.ProcessId -in $ids -and (-not $Class -or $_.Class -eq "DesktopExtension.$Class") -and (-not $Visible -or $_.Visible) })
}

# Starts the program and waits for its top bar. NoWait returns at once, to stop it while it starts.
function Start-Luardex {
    param([string[]]$Arguments = @(), [switch]$NoWait)
    $run = Get-Run
    # A second copy ends at once, and the windows of the first would pass for its own.
    if (@(Get-LuardexProcess -All).Count) { throw 'Luardex is already running. Use Stop-Luardex first.' }
    $run.since = Get-Date
    $process = Start-Process -FilePath $run.app -ArgumentList (@('--dev-profile') + $Arguments) -PassThru
    if ($NoWait) { return $process }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while ($clock.Elapsed.TotalSeconds -lt 15) {
        if ($process.HasExited) { throw "Luardex ended at once with exit code $($process.ExitCode)." }
        if (@(Get-LuardexWindow -Class Bar -Visible | Where-Object ProcessId -eq $process.Id).Count) { return $process }
        Start-Sleep -Milliseconds 100
    }
    throw 'The top bar did not appear within 15 seconds.'
}

# Asks the program to end and checks that nothing of it is left. That it had already ended is an error: it crashed.
function Stop-Luardex {
    if (-not @(Get-LuardexProcess).Count) { throw 'Luardex was not running any more: it ended by itself.' }
    $code = Invoke-Luardex '--exit'
    if ($code) { throw "--exit gave $code. See docs/recovery.md." }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while (@(Get-LuardexProcess -All).Count) {
        if ($clock.Elapsed.TotalSeconds -gt 5) { throw "$(@(Get-LuardexProcess -All).Count) process(es) remain after --exit." }
        Start-Sleep -Milliseconds 100
    }
}

# Ends the main process of the program under test the hard way; its guard stays unless -Guard. Gives how many were ended.
function Stop-LuardexHard {
    param([switch]$Guard)
    $found = @(Get-LuardexProcess -All:$Guard)
    if (-not $found.Count) { throw 'No process of the program under test was found.' }
    $found | Stop-Process -Force
    $found.Count
}

# Opens a page and gives the windows that are then on screen. Nothing on screen is an error.
function Open-LuardexRoute {
    param([Parameter(Mandatory)][string]$Route, [double]$Seconds = 1.5)
    # Without a running copy, --open would start one and wait for it.
    if (-not @(Get-LuardexWindow -Class Bar).Count) { throw 'Luardex is not running.' }
    $code = Invoke-Luardex '--open', $Route
    if ($code) { throw "--open $Route gave $code." }
    Start-Sleep -Milliseconds ([int]($Seconds * 1000))
    $shown = @(Get-LuardexWindow -Visible | Where-Object { $_.Class -in 'DesktopExtension.Panel', 'DesktopExtension.Dropdown' })
    if (-not $shown.Count -and $Route -ne 'dock') { throw "No page is on screen after --open $Route." }
    $shown
}

# The standard taskbar of every display and the work areas, as Windows reports them now.
function Get-TaskbarState {
    $bars = @([LuardexHardware.Native]::Windows('Shell_TrayWnd')) + @([LuardexHardware.Native]::Windows('Shell_SecondaryTrayWnd'))
    if (-not $bars.Count) { throw 'Explorer has no taskbar window now.' }
    [pscustomobject]@{ at = (Get-Date).ToString('HH:mm:ss.fff'); visible = @($bars | Where-Object Visible).Count; taskbars = $bars.Count
        autoHide = [LuardexHardware.Native]::TaskbarAutoHides()
        work = @([LuardexHardware.Native]::Displays() | ForEach-Object { '{0},{1} {2}x{3}' -f $_.WorkLeft, $_.WorkTop, $_.WorkWidth, $_.WorkHeight }) -join ' / ' }
}

# Whether a state is all shown or all hidden. With two displays, one taskbar that came back is not enough.
function Test-Taskbar {
    param([Parameter(Mandatory)]$State, [Parameter(Mandatory)][bool]$Visible)
    if ($Visible) { $State.taskbars -gt 0 -and $State.visible -eq $State.taskbars } else { $State.visible -eq 0 }
}

# Waits for every taskbar to be shown or hidden and gives how many seconds it took.
function Wait-Taskbar {
    param([Parameter(Mandatory)][bool]$Visible, [double]$Seconds = 15)
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $now = $null
    while ($clock.Elapsed.TotalSeconds -lt $Seconds) {
        try { $now = Get-TaskbarState } catch { $now = $null } # Explorer may be starting.
        if ($now -and (Test-Taskbar $now $Visible)) { return [math]::Round($clock.Elapsed.TotalSeconds, 2) }
        Start-Sleep -Milliseconds 50
    }
    throw "Not every taskbar was $(if ($Visible) { 'shown' } else { 'hidden' }) within $Seconds seconds ($($now.visible) of $($now.taskbars) visible)."
}

# The lines of the diagnostic log since a time: by default since the last start, so that an earlier run cannot answer.
function Read-LuardexLog {
    param([datetime]$After = (Get-Run).since)
    $culture = [Globalization.CultureInfo]::InvariantCulture
    foreach ($name in 'diagnostics.previous.log', 'diagnostics.log') { # The log is moved aside when it is full.
        $file = Join-Path (Get-Run).logs $name
        if (-not (Test-Path -LiteralPath $file)) { continue }
        # Each file starts with a new record. Keep continuation lines only for a record in the requested run.
        $includeRecord = $false
        foreach ($line in Get-Content -LiteralPath $file -Encoding UTF8) {
            $time = [datetime]::MinValue
            if ($line.Length -ge 23 -and [datetime]::TryParseExact($line.Substring(0, 23), 'yyyy-MM-dd HH:mm:ss.fff', $culture, 'None', [ref]$time)) {
                $includeRecord = $time -ge $After
            }
            if ($includeRecord) { $line }
        }
    }
}

# Lines with this text since the last start, newest last. None is an error.
function Get-LuardexLog {
    param([Parameter(Mandatory)][string]$Text, [int]$Last = 3, [datetime]$After = (Get-Run).since)
    $lines = @(Read-LuardexLog -After $After | Where-Object { $_.Contains($Text) } | Select-Object -Last $Last)
    if (-not $lines.Count) { throw "The log has no '$Text' since $($After.ToString('HH:mm:ss'))." }
    $lines
}

# Keeps the log since a time as evidence, without the names of the user and the computer. Read it before sharing.
function Save-LuardexLog {
    param([Parameter(Mandatory)][string]$Name, [datetime]$After = (Get-Run).since)
    $lines = @(Read-LuardexLog -After $After)
    if (-not $lines.Count) { throw "The log has nothing since $($After.ToString('HH:mm:ss'))." }
    foreach ($private in $env:USERNAME, $env:COMPUTERNAME) {
        if ($private) { $lines = @($lines | ForEach-Object { [regex]::Replace($_, [regex]::Escape($private), '***', 'IgnoreCase') }) }
    }
    Set-Content -LiteralPath (Join-Path (Get-Run).evidence "$Name.log") -Value $lines -Encoding UTF8
    "$($lines.Count) lines in $Name.log"
}

# Main process, guard and plugins together. Do not touch the PC while it runs.
function Measure-LuardexIdle {
    param([ValidateRange(10, 600)][int]$Seconds = 60)
    $app = (Get-Run).app
    $read = {
        $all = @(Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId, ExecutablePath)
        $ids = @($all | Where-Object ExecutablePath -eq $app | ForEach-Object ProcessId)
        if (-not $ids.Count) { throw 'Luardex is not running.' }
        do { $more = @($all | Where-Object { $_.ParentProcessId -in $ids -and $_.ProcessId -notin $ids } | ForEach-Object ProcessId); $ids += $more } while ($more.Count)
        $rows = @(Get-CimInstance Win32_PerfRawData_PerfProc_Process | Where-Object { $_.IDProcess -in $ids })
        [pscustomobject]@{ ids = (@($rows | ForEach-Object IDProcess) | Sort-Object) -join ','; count = $rows.Count; time = [double]$rows[0].Timestamp_Sys100NS
            cpu = ($rows | Measure-Object PercentProcessorTime -Sum).Sum; mib = ($rows | Measure-Object WorkingSetPrivate -Sum).Sum / 1MB }
    }
    $first = & $read; Start-Sleep -Seconds $Seconds; $second = & $read
    if ($first.ids -ne $second.ids) { throw 'A process started or ended while measuring. Measure again.' }
    [pscustomobject]@{ processes = $second.count; seconds = $Seconds; privateWorkingSetMiB = [math]::Round($second.mib, 1)
        cpuPercent = [math]::Round(100 * ($second.cpu - $first.cpu) / ($second.time - $first.time) / [Environment]::ProcessorCount, 3) }
}

function Get-LuardexObjects {
    $main = @(Get-LuardexProcess)
    if ($main.Count -ne 1) { throw "Expected one main process, found $($main.Count)." }
    $process = $main[0]
    [pscustomobject]@{ gdi = [LuardexHardware.Native]::GuiObjects($process.Handle, 0); user = [LuardexHardware.Native]::GuiObjects($process.Handle, 1)
        handles = $process.HandleCount; threads = $process.Threads.Count; privateMiB = [math]::Round($process.PrivateMemorySize64 / 1MB, 1) }
}

# Records one item. A pass needs Windows 11 at its own screen, what was seen, and a file that shows it.
function Write-HardwareResult {
    param([Parameter(Mandatory)][ValidatePattern('^HW-[A-Z]\d{2}$')][string]$Id,
        [Parameter(Mandatory)][ValidateSet('pass', 'fail', 'partial', 'blocked')][string]$Result,
        [Parameter(Mandatory)][ValidatePattern('^\d+/\d+$')][string]$Attempts, [Parameter(Mandatory)][string]$Seen,
        [string[]]$Evidence = @(), [string]$Conditions = '')
    $run = Get-Run
    if ($Result -eq 'pass' -and -not $run.counts) { throw 'A result from another Windows or over remote desktop is not a pass.' }
    if ($Result -eq 'pass' -and -not $Evidence.Count) { throw 'A pass needs evidence.' }
    $good, $tried = $Attempts -split '/' | ForEach-Object { [int]$_ }
    if ($tried -lt 1 -or $good -gt $tried) { throw 'Attempts is <times it worked>/<times tried>.' }
    if ($Result -eq 'pass' -and $good -ne $tried) { throw 'It did not work every time: use partial or fail.' }
    foreach ($file in $Evidence) { if (-not (Test-Path -LiteralPath (Join-Path $run.evidence $file))) { throw "No such evidence: $file" } }
    [pscustomobject]@{ id = $Id; result = $Result; attempts = $Attempts; seen = $Seen; evidence = $Evidence; conditions = $Conditions
        commit = $run.commit; at = (Get-Date).ToString('s') } | ConvertTo-Json -Compress |
        Add-Content -LiteralPath (Join-Path $run.evidence 'results.jsonl') -Encoding UTF8
}

# One table with every item of the instructions: an item without a record stays 未実施. Refuses private text.
function Export-HardwareReport {
    param([Parameter(Mandatory)][string]$Instructions)
    $run = Get-Run
    $source = Get-Content -LiteralPath $Instructions -Encoding UTF8
    $items = @($source | Select-String '^### (HW-[A-Z]\d{2}) (.+)$')
    if (-not $items.Count) {
        $items = @($source | Select-String '^\| (HW-[A-Z]\d{2}) \| ([^|]+?) \|')
    }
    if (-not $items.Count) { throw 'The instructions list no items.' }
    $file = Join-Path $run.evidence 'results.jsonl'
    $records = @(if (Test-Path -LiteralPath $file) { Get-Content -LiteralPath $file -Encoding UTF8 | ForEach-Object { $_ | ConvertFrom-Json } })
    $names = @{ pass = '合格'; fail = '不合格'; partial = '一部'; blocked = '実行できない' }
    $lines = @('| 項目 | 結果 | 成功/試行 | 見たこと | 証跡 | コミット |', '| --- | --- | --- | --- | --- | --- |')
    foreach ($item in $items) {
        $id = $item.Matches[0].Groups[1].Value
        $last = $records | Where-Object id -eq $id | Select-Object -Last 1
        $title = "$id $($item.Matches[0].Groups[2].Value)"
        $lines += if ($last) { "| $title | $($names[$last.result]) | $($last.attempts) | $(($last.seen -replace '\|', '/') -replace '\s+', ' ') | $($last.evidence -join '、') | $($last.commit.Substring(0, 7)) |" }
            else { "| $title | 未実施 | - | - | - | - |" }
    }
    $text = $lines -join "`r`n"
    foreach ($private in $env:USERNAME, $env:COMPUTERNAME, $env:USERPROFILE) {
        if ($private -and $private.Length -gt 2 -and $text.IndexOf($private, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw 'The report holds a user, computer or folder name. Correct the record first.' }
    }
    $report = Join-Path $run.evidence 'report.md'
    Set-Content -LiteralPath $report -Value $text -Encoding UTF8
    $report
}

Export-ModuleMember -Function Initialize-HardwareRun, Get-HardwareEnvironment, Invoke-Luardex, Get-LuardexProcess, Get-LuardexWindow,
    Start-Luardex, Stop-Luardex, Stop-LuardexHard, Open-LuardexRoute, Get-TaskbarState, Test-Taskbar, Wait-Taskbar, Read-LuardexLog,
    Get-LuardexLog, Save-LuardexLog, Measure-LuardexIdle, Get-LuardexObjects, Write-HardwareResult, Export-HardwareReport
