#include "recovery/recovery.h"
#include "core/data_profile.h"
#include "recovery/recovery_journal.h"
#include "core/storage.h"
#include "recovery/taskbar_transaction.h"
#include <atomic>

namespace dx {
namespace {
ULONGLONG createdAt(HANDLE process) {
    FILETIME time{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(process, &time, &exit, &kernel, &user)) return 0;
    return (static_cast<ULONGLONG>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}
DWORD sessionId() {
    DWORD session{};
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return session;
}
fs::path journal() {
    // Older builds and standalone recovery use the same session journal.
    const auto& folder = profileDataPath(DataProfile::product);
    return folder.empty() ? fs::path{} : folder / (L"taskbar-" + std::to_wstring(sessionId()) + L".state");
}
// Auto-hide is a setting of the user that outlives the session, so a later logon has to find this record.
fs::path barStateFile() {
    const auto& folder = profileDataPath(DataProfile::product);
    return folder.empty() ? fs::path{} : folder / L"taskbar-space.state";
}
std::optional<UINT> barState() {
    if (!FindWindowW(L"Shell_TrayWnd", nullptr)) return std::nullopt;
    APPBARDATA data{sizeof(data)};
    return static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &data));
}
void setBarState(UINT state) {
    APPBARDATA data{sizeof(data)};
    data.hWnd = FindWindowW(L"Shell_TrayWnd", nullptr);
    data.lParam = static_cast<LPARAM>(state);
    SHAppBarMessage(ABM_SETSTATE, &data);
}
struct JournalLock {
    HANDLE handle{CreateMutexW(nullptr, FALSE, L"Local\\DesktopExtension.TaskbarJournal")};
    bool locked{};
    explicit JournalLock(DWORD wait = 1500) {
        if (handle) {
            DWORD result = WaitForSingleObject(handle, wait);
            locked = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
        }
    }
    ~JournalLock() { if (locked) ReleaseMutex(handle); if (handle) CloseHandle(handle); }
};
// Each guard has events of its own: one that got ready too late must not answer or take the heartbeats of the next.
std::wstring eventName(DWORD pid, ULONGLONG created, unsigned launch, const wchar_t* suffix) {
    return L"Local\\DesktopExtension." + std::to_wstring(pid) + L"." + std::to_wstring(created) + L"." +
        std::to_wstring(launch) + suffix;
}
bool taskbarClass(HWND window, bool secondaryOnly = false) {
    wchar_t name[64]{};
    GetClassNameW(window, name, static_cast<int>(std::size(name)));
    return std::wstring_view(name) == L"Shell_SecondaryTrayWnd" ||
        (!secondaryOnly && std::wstring_view(name) == L"Shell_TrayWnd");
}
std::vector<HWND> trays() {
    std::vector<HWND> result;
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        if (taskbarClass(window)) reinterpret_cast<std::vector<HWND>*>(data)->push_back(window);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&result));
    return result;
}
Tray stamp(HWND window) {
    DWORD pid{}; GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    auto created = process ? createdAt(process) : 0;
    if (process) CloseHandle(process);
    return {reinterpret_cast<UINT_PTR>(window), pid, created};
}
bool stillRecorded(const Tray& original) {
    HWND window = reinterpret_cast<HWND>(original.window);
    if (!taskbarClass(window)) return false;
    const Tray current = stamp(window);
    return current.pid == original.pid && current.created && current.created == original.created;
}
bool tuckedAway(HWND window) {
    RECT bounds{};
    MONITORINFO monitor{sizeof(monitor)};
    return IsWindowVisible(window) && GetWindowRect(window, &bounds) &&
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) &&
        taskbarTucked(bounds, monitor.rcMonitor, 6);
}
// Every show is requested before one shared wait, so a stalled tray neither stops nor delays the others.
std::vector<HWND> reveal(const std::vector<HWND>& windows, bool wait) {
    std::vector<HWND> requested, hidden;
    for (HWND window : windows) {
        // An earlier asynchronous hide may still be queued while the window appears visible.
        if (ShowWindowAsync(window, SW_SHOWNA)) requested.push_back(window);
        else if (IsWindow(window)) hidden.push_back(window);
    }
    const auto waiting = [](HWND window) { return IsWindow(window) && !IsWindowVisible(window); };
    for (int i=0;wait&&i<80&&std::any_of(requested.begin(), requested.end(), waiting);++i) Sleep(25);
    for (HWND window : requested) if (waiting(window)) hidden.push_back(window);
    return hidden;
}
}
bool taskbarVisible() {
    auto windows = trays();
    return std::any_of(windows.begin(), windows.end(), [](HWND hwnd) { return IsWindowVisible(hwnd); });
}
namespace {
bool restoreTrays(bool explicitlyRequested, bool wait) {
    const auto path = journal();
    // Without a journal location nothing can have been hidden through it.
    const auto contents = path.empty() ? Journal{JournalStatus::missing, {}} : readJournal(path);
    if (contents.status == JournalStatus::unreadable) log(L"Taskbar journal unreadable; kept");
    const auto result = restoreJournal(contents, explicitlyRequested,
        {stillRecorded, trays, [wait](const auto& windows) { return reveal(windows, wait); }});
    if (explicitlyRequested && result.revealed) log(L"Taskbar shown by explicit recovery");
    if (contents.status == JournalStatus::corrupt && result.action == JournalAction::keep) log(L"Taskbar journal corrupt; kept");
    if (result.action == JournalAction::keep) return result.restored;
    const bool settled = settleJournal(path, result.action);
    if (result.action == JournalAction::remove) {
        if (settled) log(L"Taskbar journal restored");
        return settled && result.restored;
    }
    // The trays are visible, so a failed rename must not go on blocking startup or recovery.
    log(settled ? L"Damaged taskbar journal quarantined" : L"Damaged taskbar journal could not be renamed");
    return result.restored;
}
TaskbarResult restoreOnce(bool explicitlyRequested, DWORD lockWait, bool wait) {
    JournalLock lock(lockWait);
    if (!lock.locked) return {};
    // The trays first: showing them does not wait for Explorer, changing the bar state does.
    const bool shown = restoreTrays(explicitlyRequested, wait);
    const auto path = barStateFile();
    std::optional<UINT> previousSpace;
    const bool space = path.empty() || restoreBarState(path, {barState, setBarState}, &previousSpace);
    if (!space) log(L"Taskbar auto-hide state not restored; kept");
    return {shown, space, previousSpace};
}
}
TaskbarResult tryRestoreTaskbar(bool explicitlyRequested) {
    return restoreOnce(explicitlyRequested, 0, false);
}
TaskbarResult restoreTaskbarResult(bool explicitlyRequested, DWORD lockWait) {
    return restoreOnce(explicitlyRequested, lockWait, true);
}
bool restoreTaskbar(bool explicitlyRequested, DWORD lockWait, bool requireSpace) {
    const auto result = restoreTaskbarResult(explicitlyRequested, lockWait);
    return result.shown && (result.space || !requireSpace);
}
bool recheckTaskbarSpace(UINT previous) {
    const auto path = barStateFile();
    JournalLock lock(0);
    if (path.empty() || !lock.locked) return false;
    const auto current = barState();
    if (current && !(*current & ABS_AUTOHIDE)) return true;
    // A new record from another operation takes precedence. If Explorer is still starting, the
    // normal recovery loop will wait for the recorded value to become available again.
    const auto attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) return true;
    const auto error = GetLastError();
    return (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) &&
        atomicWrite(path, barStateRecord(previous));
}
ShellSnapshot shellSnapshot() {
    ShellSnapshot result;
    if (const HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr)) {
        const auto owner = stamp(primary);
        result.pid = owner.pid;
        result.created = owner.created;
    }
    for (HWND window : trays()) result.trays.push_back(reinterpret_cast<UINT_PTR>(window));
    return result;
}
bool Recovery::start() {
    if (guard_) { if (healthy()) return true; stop(); } // Release an exited guard before launching another.
    const DWORD pid = GetCurrentProcessId();
    const auto created = createdAt(GetCurrentProcess());
    static std::atomic<unsigned> launches{};
    const unsigned launch = ++launches;
    auto readyName = eventName(pid, created, launch, L".ready");
    auto pulseName = eventName(pid, created, launch, L".pulse");
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, readyName.c_str());
    pulse_ = CreateEventW(nullptr, FALSE, FALSE, pulseName.c_str());
    wchar_t exe[32768]{}; GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    std::wstring command = L"\"" + std::wstring(exe) + L"\" ";
    if (dataProfile() == DataProfile::development) command += std::wstring(developmentProfileOption) + L" ";
    command += L"--guard " + std::to_wstring(pid) + L" " + std::to_wstring(created) + L" " + std::to_wstring(launch);
    STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION child{};
    bool ok = ready && pulse_ && CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
        nullptr, &startup, &child);
    if (ok) {
        guard_ = child.hProcess;
        CloseHandle(child.hThread);
        HANDLE wait[]{ready, guard_};
        ok = WaitForMultipleObjects(2, wait, FALSE, 1500) == WAIT_OBJECT_0 && healthy();
    }
    if (ready) CloseHandle(ready);
    if (!ok) {
        // Left alone, a guard that gets ready later hears no heartbeat, and after 15 seconds it would show the taskbar
        // that a later guard keeps hidden. It has not been relied on yet, so nothing is lost with it.
        if (healthy() && !TerminateProcess(guard_, 2)) log(L"A guard that did not answer in time could not be ended");
        stop();
    }
    return ok;
}
bool Recovery::releaseTaskbarSpace() {
    if (!healthy()) return false;
    const auto path = barStateFile();
    if (path.empty()) return false;
    JournalLock lock;
    const auto current = barState();
    if (!lock.locked || !current) return false;
    if (*current & ABS_AUTOHIDE) return true; // Already auto-hidden, by the user or by an earlier call.
    // Written before the change, so that an interrupted change is still undone.
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        if (GetLastError() != ERROR_FILE_NOT_FOUND || !atomicWrite(path, barStateRecord(*current))) return false;
    } else if (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) {
        return false;
    }
    if (!healthy()) return false;
    setBarState(*current | ABS_AUTOHIDE);
    const auto changed = barState();
    const bool released = changed && (*changed & ABS_AUTOHIDE);
    log(released ? L"Taskbar space released under guard" : L"Taskbar space unchanged");
    return released;
}
bool Recovery::hideTuckedTaskbar(bool slidOutToo, bool counted) {
    const auto needsHide = [slidOutToo](HWND window) {
        return tuckedAway(window) ||
            (slidOutToo && IsWindowVisible(window) && taskbarClass(window, true));
    };
    // Window checks first, so that the usual call costs no lock and no file access.
    bool visible = false;
    for (const auto name : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"})
        for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, name, nullptr)) != nullptr;)
            visible = visible || needsHide(window);
    if (!visible || !healthy()) return true;
    // A restore holds this lock and removes the journal when it is done, so it cannot be undone here.
    JournalLock lock(0);
    const auto path = journal();
    if (path.empty()) return true;
    if (!lock.locked) return false;
    const auto contents = readJournal(path);
    if (contents.status != JournalStatus::complete) return contents.status != JournalStatus::unreadable;
    // Only recorded trays: a restore would not bring back any other one.
    for (const Tray& tray : contents.trays) {
        const HWND window = reinterpret_cast<HWND>(tray.window);
        if (needsHide(window) && stillRecorded(tray) && !ShowWindowAsync(window, SW_HIDE) && slidOutToo)
            log(L"Unable to hide a taskbar again after startup");
    }
    if (!additionsLeft_) return true;
    std::vector<Tray> late;
    for (const HWND window : trays()) {
        if (needsHide(window) && std::none_of(contents.trays.begin(), contents.trays.end(),
            [&](const Tray& tray) { return reinterpret_cast<HWND>(tray.window) == window; })) late.push_back(stamp(window));
    }
    if (late.empty()) return true;
    if (counted) --additionsLeft_;
    const bool hidden = addToJournalAndHide(contents.trays, late,
        [&](const std::string& bytes) { return atomicWrite(path, bytes); },
        stillRecorded, [this] { return healthy(); },
        [](const Tray& tray) { return ShowWindowAsync(reinterpret_cast<HWND>(tray.window), SW_HIDE) != FALSE; });
    log(hidden ? L"A taskbar that appeared late was recorded and hidden" : L"A taskbar that appeared late stays");
    return hidden;
}
bool Recovery::hideTaskbar() {
    if (!healthy()) return false;
    const auto path = journal();
    if (path.empty()) return false;
    JournalLock lock;
    if (!lock.locked || GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES ||
        GetLastError() != ERROR_FILE_NOT_FOUND) return false;
    std::vector<Tray> changes;
    for (HWND window : trays()) {
        if (IsWindowVisible(window)) changes.push_back(stamp(window));
    }
    const bool ok = journalAndHide(changes,
        [&](const std::string& bytes) { return atomicWrite(path, bytes); },
        stillRecorded, [this] { return healthy(); },
        [](const Tray& tray) { return ShowWindowAsync(reinterpret_cast<HWND>(tray.window), SW_HIDE); });
    if (ok) log(L"Taskbar hide requested under guard");
    additionsLeft_ = ok ? 8 : 0;
    return ok;
}
void Recovery::heartbeat() const { if (pulse_) SetEvent(pulse_); }
bool Recovery::healthy() const { return guard_ && WaitForSingleObject(guard_, 0) == WAIT_TIMEOUT; }
void Recovery::stop() {
    if (guard_) { CloseHandle(guard_); guard_ = nullptr; }
    if (pulse_) { CloseHandle(pulse_); pulse_ = nullptr; }
}
Recovery::~Recovery() { stop(); }
int runGuard(DWORD pid, ULONGLONG created, unsigned launch, const wchar_t* instanceMutex) {
    HANDLE owner = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!owner) return 2;
    if (createdAt(owner) != created) { CloseHandle(owner); return 2; }
    HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, eventName(pid, created, launch, L".ready").c_str());
    HANDLE pulse = OpenEventW(SYNCHRONIZE, FALSE, eventName(pid, created, launch, L".pulse").c_str());
    if (!ready || !pulse) {
        if (ready) CloseHandle(ready);
        if (pulse) CloseHandle(pulse);
        CloseHandle(owner);
        return 2;
    }
    // Windows ends processes from high shutdown levels to low, and they start at 0x280. Below that, the
    // guard comes after the app and other programs, so a session end one of them cancels should leave it.
    if (!SetProcessShutdownParameters(0x100, SHUTDOWN_NORETRY)) log(L"Guard shutdown order unchanged");
    SetEvent(ready);
    CloseHandle(ready);
    HANDLE wait[]{owner, pulse};
    int missed = 0;
    for (;;) {
        DWORD result = WaitForMultipleObjects(2, wait, FALSE, 5000);
        if (result == WAIT_OBJECT_0 || result == WAIT_FAILED) break;
        missed = result == WAIT_TIMEOUT ? missed + 1 : 0;
        if (missed >= 3) {
            log(L"Guard heartbeat timeout");
            restoreTaskbar();
            break;
        }
    }
    const auto ended = GetTickCount64();
    int failures = 0;
    bool ok = false;
    const auto successor = [&] {
        const HANDLE instance = OpenMutexW(SYNCHRONIZE, FALSE, instanceMutex);
        if (instance) CloseHandle(instance);
        return instance != nullptr;
    };
    while (true) {
        ok = restoreTaskbar();
        if (ok) break;
        ++failures;
        if (!guardRetries(failures, GetTickCount64() - ended, successor())) break;
        Sleep(250);
    }
    if (!ok) log(L"Guard could not confirm the taskbar; the record is kept for the next start");
    CloseHandle(pulse); CloseHandle(owner);
    return ok ? 0 : 3;
}
}
