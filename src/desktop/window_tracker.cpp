#include "desktop/window_tracker.h"

namespace dx {
namespace {
HWND eventTarget{};
void CALLBACK trackEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    if (!eventTarget || !hwnd || child != CHILDID_SELF || object != OBJID_WINDOW) return;
    if (event == EVENT_OBJECT_LOCATIONCHANGE && hwnd != GetForegroundWindow()) return;
    PostMessageW(eventTarget, WM_TRACK, 0, 0);
}
bool frameBounds(HWND window, RECT& result) {
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &result, sizeof(result))) ||
        GetWindowRect(window, &result);
}
bool nearMonitor(RECT window, RECT screen) {
    return window.left <= screen.left + 2 && window.top <= screen.top + 2 &&
        window.right >= screen.right - 2 && window.bottom >= screen.bottom - 2;
}
}
void WindowTracker::start(HWND target) {
    eventTarget = target;
    CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&desktops_));
    constexpr DWORD relevant[]{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND,
        EVENT_SYSTEM_MOVESIZEEND, EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, EVENT_OBJECT_LOCATIONCHANGE,
        EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED};
    for (DWORD event : relevant) {
        auto hook = SetWinEventHook(event, event, nullptr, trackEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (hook) hooks_.push_back(hook);
    }
    refresh();
}
void WindowTracker::stop() {
    for (auto hook : hooks_) UnhookWinEvent(hook);
    hooks_.clear(); eventTarget = nullptr; desktops_.Reset();
}
std::vector<std::wstring> WindowTracker::programs() const {
    struct Search { const WindowTracker& self; std::vector<std::wstring> paths; } search{*this,{}};
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& search = *reinterpret_cast<Search*>(data);
        if (!IsWindowVisible(window) || !GetWindowTextLengthW(window)) return TRUE;
        DWORD pid{}; GetWindowThreadProcessId(window, &pid);
        if (!pid || pid == GetCurrentProcessId()) return TRUE;
        const auto name = windowClassName(window);
        if (name == L"Progman" || name == L"WorkerW" || name == L"Shell_TrayWnd" || name == L"Shell_SecondaryTrayWnd") return TRUE;
        LONG_PTR styles = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if ((styles & WS_EX_TOOLWINDOW) || (GetWindow(window, GW_OWNER) && !(styles & WS_EX_APPWINDOW))) return TRUE;
        // Cloaked and on this desktop is a window Windows keeps without showing it.
        DWORD cloaked{};
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        BOOL current = TRUE;
        if (cloaked && (!search.self.desktops_ ||
            FAILED(search.self.desktops_->IsWindowOnCurrentVirtualDesktop(window, &current)) || current)) return TRUE;
        search.paths.push_back(processPath(window));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.paths;
}
void WindowTracker::refresh() {
    entries_.clear();
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& self = *reinterpret_cast<WindowTracker*>(data);
        if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;
        DWORD pid{}; GetWindowThreadProcessId(window, &pid);
        if (!pid || pid == GetCurrentProcessId()) return TRUE;
        const auto name = windowClassName(window);
        if (name == L"Progman" || name == L"WorkerW" || name == L"Shell_TrayWnd" || name == L"Shell_SecondaryTrayWnd") return TRUE;
        LONG_PTR styles = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if ((styles & WS_EX_TOOLWINDOW) || (GetWindow(window, GW_OWNER) && !(styles & WS_EX_APPWINDOW))) return TRUE;
        DWORD cloaked{};
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        if (cloaked) return TRUE;
        BOOL current = TRUE;
        if (self.desktops_ && SUCCEEDED(self.desktops_->IsWindowOnCurrentVirtualDesktop(window, &current)) && !current) return TRUE;
        auto title = windowText(window);
        if (title.empty()) return TRUE;
        RECT bounds{};
        if (frameBounds(window, bounds))
            self.entries_.push_back({window, std::move(title), processPath(window), bounds,
                IsZoomed(window) || IsWindowArranged(window)});
        return TRUE;
    }, reinterpret_cast<LPARAM>(this));
}
bool WindowTracker::overlaps(RECT area, bool ignoreFollowing) const {
    return std::any_of(entries_.begin(), entries_.end(), [&](const auto& e) {
        return !(ignoreFollowing && e.followsWorkArea) && rectOverlap(e.bounds, area);
    });
}
bool WindowTracker::fullscreen(HWND window) const {
    if (!window || IsIconic(window) || !IsWindowVisible(window) || IsZoomed(window)) return false;
    auto name = windowClassName(window);
    if (name == L"Progman" || name == L"WorkerW" || name == L"Shell_TrayWnd") return false;
    DWORD pid{}; GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId()) return false;
    MONITORINFO monitor{sizeof(monitor)}; RECT rect{};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor) ||
        !frameBounds(window, rect) || !nearMonitor(rect, monitor.rcMonitor)) return false;
    return !name.empty();
}
bool knownGame(HWND foreground, const std::wstring& include, const std::wstring& exclude) {
    const auto exe = fs::path(processPath(foreground)).filename().wstring();
    if (exe.empty() || (!exclude.empty() && equal(exe, exclude))) return false;
    if (!include.empty() && equal(exe, include)) return true;
    constexpr std::wstring_view common[]{L"osu!.exe", L"osu.exe", L"eldenring.exe", L"cs2.exe",
        L"VALORANT-Win64-Shipping.exe", L"FortniteClient-Win64-Shipping.exe", L"Overwatch.exe", L"Cyberpunk2077.exe", L"Minecraft.Windows.exe"};
    if (std::any_of(std::begin(common), std::end(common), [&](auto item) { return equal(exe, item); })) return true;
    QUERY_USER_NOTIFICATION_STATE state{};
    // Presentation/fullscreen notifications alone cannot identify a game.
    return SUCCEEDED(SHQueryUserNotificationState(&state)) && state == QUNS_RUNNING_D3D_FULL_SCREEN
        && (windowClassName(foreground) == L"UnrealWindow" || windowClassName(foreground) == L"UnityWndClass");
}
}
