#include "desktop/window_tracker.h"

namespace dx {
namespace {
HWND eventTarget{};
const WindowTracker* eventTracker{};
void CALLBACK trackEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    if (!eventTarget || !hwnd || child != CHILDID_SELF || object != OBJID_WINDOW) return;
    if (eventTracker->concerns(event, hwnd)) PostMessageW(eventTarget, WM_TRACK, 0, 0);
}
// A window a person could switch to, whatever its title. Asks nothing of the program that owns it.
bool switchable(HWND window) {
    const auto styles = GetWindowLongPtrW(window, GWL_EXSTYLE);
    return !(styles & WS_EX_TOOLWINDOW) && (!GetWindow(window, GW_OWNER) || (styles & WS_EX_APPWINDOW));
}
bool cloaked(HWND window) {
    DWORD state{};
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &state, sizeof(state));
    return state != 0;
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
    eventTarget = target; eventTracker = this;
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
    hooks_.clear(); eventTarget = nullptr; eventTracker = nullptr; desktops_.Reset();
}
bool WindowTracker::concerns(DWORD event, HWND window) const {
    // A window that is gone has no style any more: its end is passed on.
    if (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) return false;
    if (event == EVENT_OBJECT_LOCATIONCHANGE) return window == GetForegroundWindow();
    if (event != EVENT_OBJECT_NAMECHANGE) return true;
    // Some programs write their progress into the title many times a second. All that counts here is whether
    // there is one, so a listed window has nothing new to say, and one that cannot be listed never has.
    return std::none_of(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.hwnd == window; }) &&
        IsWindowVisible(window) && !IsIconic(window) && switchable(window) && !cloaked(window);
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
        if (!switchable(window)) return TRUE;
        // Cloaked and on this desktop is a window Windows keeps without showing it.
        BOOL current = TRUE;
        if (cloaked(window) && (!search.self.desktops_ ||
            FAILED(search.self.desktops_->IsWindowOnCurrentVirtualDesktop(window, &current)) || current)) return TRUE;
        search.paths.push_back(processPath(window));
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.paths;
}
CoverWindow coverWindow(HWND window, const RECT& bounds) {
    CoverWindow cover;
    cover.window = window;
    cover.bounds = bounds;
    cover.maximized = IsZoomed(window) != FALSE;
    MONITORINFO monitor{sizeof(monitor)};
    cover.fillsScreen = GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor) &&
        nearMonitor(bounds, monitor.rcMonitor);
    const auto styles = GetWindowLongPtrW(window, GWL_EXSTYLE);
    cover.translucent = (styles & WS_EX_TRANSPARENT) != 0;
    if (styles & WS_EX_LAYERED) {
        // Refused for one that draws itself with an alpha per pixel, which then counts as see-through.
        BYTE alpha{}; DWORD how{};
        cover.translucent = cover.translucent || !GetLayeredWindowAttributes(window, nullptr, &alpha, &how) ||
            (how & LWA_COLORKEY) || ((how & LWA_ALPHA) && alpha < 255);
    }
    RECT region{};
    cover.shaped = GetWindowRgnBox(window, &region) != ERROR;
    cover.cloaked = cloaked(window);
    cover.minimized = IsIconic(window) != FALSE;
    return cover;
}
bool minimizedApp(HWND window) {
    return IsWindowVisible(window) && IsIconic(window) && !GetWindow(window, GW_OWNER) &&
        !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW);
}
bool holdsDesktopIcons(HWND window, std::wstring_view className) {
    return (className == L"Progman" || className == L"WorkerW") &&
        FindWindowExW(window, nullptr, L"SHELLDLL_DefView", nullptr);
}
void WindowTracker::refresh() {
    entries_.clear();
    covers_ = {};
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& self = *reinterpret_cast<WindowTracker*>(data);
        if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;
        DWORD pid{}; GetWindowThreadProcessId(window, &pid);
        if (!pid || pid == GetCurrentProcessId()) return TRUE;
        const auto name = windowClassName(window);
        if (holdsDesktopIcons(window, name)) self.covers_.underDesktop = true; // EnumWindows goes top to bottom.
        if (name == L"Progman" || name == L"WorkerW" || name == L"Shell_TrayWnd" || name == L"Shell_SecondaryTrayWnd") return TRUE;
        if (!switchable(window) || cloaked(window)) return TRUE;
        BOOL current = TRUE;
        if (self.desktops_ && SUCCEEDED(self.desktops_->IsWindowOnCurrentVirtualDesktop(window, &current)) && !current) return TRUE;
        RECT bounds{};
        if (!frameBounds(window, bounds)) return TRUE;
        // A window without a title hides as well as one with it.
        if (!self.covers_.underDesktop) self.covers_.add(coverWindow(window, bounds));
        auto title = windowText(window);
        if (title.empty()) return TRUE;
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
