// Which events of other programs' windows make Luardex look at all windows again, and which windows hide what lies
// on the desktop. The windows are real ones; another process shows those that have to be seen by the tracker, as a
// program's own windows never are.
#include "desktop/window_tracker.h"
#include "plugins/widget_place.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
void require(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}
HWND make(const wchar_t* title, DWORD style, DWORD extended = 0, HWND parent = nullptr) {
    const HWND window = CreateWindowExW(extended | WS_EX_NOACTIVATE, L"STATIC", title, style, 40, 40, 200, 120, parent, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "could not create a window");
    return window;
}
void pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
}
constexpr wchar_t listedTitle[] = L"Luardex window events";
RECT primaryScreen() {
    MONITORINFO monitor{sizeof(monitor)};
    require(GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor) != FALSE, "no monitor");
    return monitor.rcMonitor;
}

// The other program: shows one titled window, and one without a title over the whole screen, until its event is set.
int show(const wchar_t* eventName) {
    const HANDLE done = OpenEventW(SYNCHRONIZE, FALSE, eventName);
    if (!done) return 2;
    make(listedTitle, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    const HWND full = make(L"", WS_POPUP);
    const RECT screen = primaryScreen();
    SetWindowPos(full, HWND_TOP, screen.left, screen.top, screen.right - screen.left, screen.bottom - screen.top,
        SWP_NOACTIVATE | SWP_SHOWWINDOW);
    for (int i = 0; i < 1500 && WaitForSingleObject(done, 20) == WAIT_TIMEOUT; ++i) pump();
    return 0;
}

void checkKinds() {
    dx::WindowTracker tracker;
    const HWND top = make(L"title", WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    const HWND child = make(L"child", WS_CHILD | WS_VISIBLE, 0, top);
    const HWND tip = make(L"tool", WS_POPUP | WS_VISIBLE, WS_EX_TOOLWINDOW);
    const HWND owned = make(L"owned", WS_POPUP | WS_VISIBLE, 0, top);
    const HWND hidden = make(L"hidden", WS_OVERLAPPEDWINDOW);
    for (const DWORD event : {EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_LOCATIONCHANGE})
        require(!tracker.concerns(event, child), "a part of a window cannot change the list");
    for (const HWND window : {top, tip, owned, hidden})
        for (const DWORD event : {EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, EVENT_SYSTEM_MINIMIZEEND, EVENT_OBJECT_CLOAKED})
            require(tracker.concerns(event, window), "a window that comes or goes was missed");
    require(tracker.concerns(EVENT_OBJECT_NAMECHANGE, top), "a window that is not listed yet may have got its title");
    for (const HWND window : {tip, owned, hidden})
        require(!tracker.concerns(EVENT_OBJECT_NAMECHANGE, window), "the title of a window that is never listed was used");
    ShowWindow(top, SW_SHOWMINNOACTIVE);
    require(!tracker.concerns(EVENT_OBJECT_NAMECHANGE, top), "the title of a minimized window was used");
    require(!tracker.concerns(EVENT_OBJECT_LOCATIONCHANGE, hidden), "a window behind the front one moved");
    if (const HWND front = GetForegroundWindow())
        require(tracker.concerns(EVENT_OBJECT_LOCATIONCHANGE, front) || front != GetForegroundWindow(), "the front window moved");
    DestroyWindow(top);
    require(tracker.concerns(EVENT_OBJECT_HIDE, top), "the end of a window was missed");
    DestroyWindow(tip); DestroyWindow(hidden);
}

// The Dock lists a minimized window by the same rule as one that is on screen.
void checkMinimized() {
    const HWND owner = make(L"owner", WS_OVERLAPPEDWINDOW);
    const HWND app = make(L"app", WS_OVERLAPPEDWINDOW | WS_VISIBLE, WS_EX_APPWINDOW, owner);
    const HWND dialog = make(L"dialog", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, owner);
    const HWND tool = make(L"tool", WS_OVERLAPPEDWINDOW | WS_VISIBLE, WS_EX_TOOLWINDOW);
    const HWND plain = make(L"plain", WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    require(!dx::minimizedApp(plain) && !dx::minimizedApp(app), "a window on screen was taken for a minimized one");
    for (const HWND window : {app, dialog, tool, plain}) ShowWindow(window, SW_SHOWMINNOACTIVE);
    require(dx::minimizedApp(plain), "a minimized window was left out");
    require(dx::minimizedApp(app), "a minimized window that asks for a place in the taskbar was left out");
    require(!dx::minimizedApp(dialog) && !dx::minimizedApp(tool), "a minimized window that is never listed was taken");
    for (const HWND window : {app, dialog, tool, plain, owner}) DestroyWindow(window);
}

void checkListed() {
    const auto name = L"Local\\Luardex.WindowEvents." + std::to_wstring(GetCurrentProcessId());
    const HANDLE done = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    require(done != nullptr, "could not create the event");
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    auto command = L"\"" + std::wstring(self) + L"\" --show " + name;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION other{};
    require(CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &other) != FALSE,
        "could not start the other program");
    dx::WindowTracker tracker;
    HWND listed{};
    const RECT screen = primaryScreen();
    bool covering = false;
    for (int i = 0; i < 500 && !(listed && covering); ++i) {
        Sleep(20);
        tracker.refresh();
        for (const auto& entry : tracker.entries()) if (entry.title == listedTitle) listed = entry.hwnd;
        for (const auto& cover : tracker.covers()) covering = covering || EqualRect(&cover.bounds, &screen);
    }
    const bool renamed = listed && tracker.concerns(EVENT_OBJECT_NAMECHANGE, listed);
    const bool hidden = listed && tracker.concerns(EVENT_OBJECT_HIDE, listed);
    SetEvent(done);
    WaitForSingleObject(other.hProcess, 10000);
    CloseHandle(other.hThread); CloseHandle(other.hProcess); CloseHandle(done);
    require(listed != nullptr, "the window of another program was not listed");
    require(covering, "a window of another program over the whole screen, without a title, was not taken to hide");
    require(!renamed, "a listed window that changes its title made the list be built again");
    require(hidden, "a listed window that went was missed");
}
}

// Which windows hide, from what they are: the rule alone, without any window.
void checkRule() {
    const RECT work{0, 0, 1920, 1040}, screen{0, 0, 1920, 1080}, widget{100, 100, 340, 220};
    const auto hidden = [](const RECT& area, std::vector<dx::CoverWindow> windows) { return dx::areaHidden(area, windows); };
    dx::CoverWindow maximized;
    maximized.bounds = work;
    maximized.maximized = true;
    auto fullScreen = maximized;
    fullScreen.bounds = screen;
    fullScreen.maximized = false;
    fullScreen.fillsScreen = true;
    require(hidden(widget, {maximized}) && hidden(widget, {fullScreen}), "a maximized or full-screen window hides");
    // A maximized window leaves out the taskbar: what reaches under it is still seen.
    const RECT low{100, 1000, 340, 1080}, edge{1680, 920, 1920, 1040};
    require(!hidden(low, {maximized}) && hidden(low, {fullScreen}) && hidden(edge, {maximized}),
        "what reaches outside the window is seen");
    require(!hidden({2000, 100, 2240, 220}, {maximized, fullScreen}), "another screen is not covered");
    require(!hidden({}, {maximized}) && !hidden(widget, {}), "nothing to hide, or nothing that hides");
    auto snapped = maximized;
    snapped.maximized = false;
    require(!hidden(widget, {snapped}), "any other window is not counted, however large");
    for (const auto change : {&dx::CoverWindow::translucent, &dx::CoverWindow::shaped, &dx::CoverWindow::cloaked,
        &dx::CoverWindow::minimized}) {
        auto through = maximized, through2 = fullScreen;
        through.*change = true;
        through2.*change = true;
        require(!hidden(widget, {through, through2}), "a window that may show something hides nothing");
        require(hidden(widget, {through, maximized}), "another one behind it still does");
    }
    // Two windows that only cover it together are not added up.
    auto left = maximized, right = maximized;
    left.bounds = {0, 0, 200, 1040};
    right.bounds = {200, 0, 1920, 1040};
    require(!hidden(widget, {left, right}), "parts of two windows were added up");
}

// What is read of real windows. None of them is shown, apart from the one that is minimized.
void checkRead() {
    const RECT screen = primaryScreen(), inside{screen.left + 40, screen.top + 40, screen.left + 240, screen.top + 160};
    const HWND plain = make(L"plain", WS_POPUP);
    const auto read = [&](const RECT& bounds) { return dx::coverWindow(plain, bounds); };
    require(dx::windowHides(read(screen)) && read(screen).fillsScreen, "a window over the whole screen");
    require(!dx::windowHides(read(inside)), "a small window");
    const HWND zoomed = make(L"zoomed", WS_OVERLAPPEDWINDOW | WS_MAXIMIZE);
    require(dx::coverWindow(zoomed, inside).maximized && dx::windowHides(dx::coverWindow(zoomed, inside)),
        "a maximized window");
    const HWND layered = make(L"layered", WS_POPUP, WS_EX_LAYERED);
    const auto layeredHides = [&] { return dx::windowHides(dx::coverWindow(layered, screen)); };
    require(!layeredHides(), "a layered window that draws itself may show what is behind it");
    SetLayeredWindowAttributes(layered, 0, 200, LWA_ALPHA);
    require(!layeredHides(), "a window that is partly clear");
    SetLayeredWindowAttributes(layered, RGB(255, 0, 255), 255, LWA_COLORKEY);
    require(!layeredHides(), "a window with a clear colour");
    SetLayeredWindowAttributes(layered, 0, 255, LWA_ALPHA);
    require(layeredHides(), "a layered window that is opaque");
    const HWND through = make(L"through", WS_POPUP, WS_EX_TRANSPARENT);
    require(!dx::windowHides(dx::coverWindow(through, screen)), "a window the pointer goes through");
    SetWindowRgn(plain, CreateRectRgn(0, 0, 100, 100), FALSE);
    require(read(screen).shaped && !dx::windowHides(read(screen)), "a window cut to a region");
    SetWindowRgn(plain, nullptr, FALSE);
    require(dx::windowHides(read(screen)), "the region was taken off");
    ShowWindow(zoomed, SW_SHOWMINNOACTIVE);
    require(!dx::windowHides(dx::coverWindow(zoomed, screen)), "a minimized window");
    for (const HWND window : {plain, zoomed, layered, through}) DestroyWindow(window);
}

// From the window of the desktop icons on, a window is behind the desktop, also while that is shown in front of the
// windows. The windows are message-only ones named as those of Explorer, which no walk over the windows meets.
void checkUnderDesktop() {
    const auto hidden = [](const wchar_t* type, HWND parent) {
        WNDCLASSW kind{};
        kind.lpfnWndProc = DefWindowProcW;
        kind.hInstance = GetModuleHandleW(nullptr);
        kind.lpszClassName = type;
        RegisterClassW(&kind); // Again is refused, which is as good.
        const HWND window = CreateWindowExW(0, type, L"", parent == HWND_MESSAGE ? 0 : WS_CHILD, 0, 0, 0, 0,
            parent, nullptr, kind.hInstance, nullptr);
        require(window != nullptr, "could not create a window of the desktop");
        return window;
    };
    const HWND icons = hidden(L"WorkerW", HWND_MESSAGE), empty = hidden(L"WorkerW", HWND_MESSAGE);
    const HWND other = hidden(L"LuardexNotTheDesktop", HWND_MESSAGE);
    hidden(L"SHELLDLL_DefView", icons);
    hidden(L"SHELLDLL_DefView", other);
    require(dx::holdsDesktopIcons(icons, L"WorkerW") && dx::holdsDesktopIcons(icons, L"Progman"),
        "the window of the desktop icons");
    require(!dx::holdsDesktopIcons(empty, L"WorkerW") && !dx::holdsDesktopIcons(other, L"LuardexNotTheDesktop"),
        "a window without the icons, or with another name");
    for (const HWND window : {icons, empty, other}) DestroyWindow(window);

    dx::CoverWindow maximized;
    maximized.bounds = {0, 0, 1920, 1040};
    maximized.maximized = true;
    auto snapped = maximized;
    snapped.maximized = false;
    dx::CoverList list;
    list.add(maximized);
    list.add(snapped);
    require(list.windows.size() == 1, "only windows that hide are gathered");
    list.underDesktop = true;
    list.add(maximized);
    require(list.windows.size() == 1, "a window behind the desktop was taken to hide");
}

// A widget the pointer reached is seen, and a window is named to the log once.
void checkCoverMarks() {
    const RECT widget{100, 100, 340, 220};
    dx::CoverWindow front;
    front.bounds = {0, 0, 1920, 1040};
    front.maximized = true;
    front.window = reinterpret_cast<HWND>(1);
    auto behind = front;
    behind.window = reinterpret_cast<HWND>(2);
    const std::vector<dx::CoverWindow> both{front, behind}, second{behind}, none;
    HWND seenUnder = front.window;
    require(!dx::widgetCover(widget, 96, both, seenUnder) && seenUnder == front.window,
        "a widget reached under a window stays seen, whatever lies behind that window");
    require(dx::widgetCover(widget, 96, second, seenUnder) && !seenUnder,
        "another window in front hides it, and the mark goes");
    require(dx::widgetCover(widget, 96, both, seenUnder) != nullptr, "the first window hides it again after that");
    seenUnder = front.window;
    require(!dx::widgetCover(widget, 96, none, seenUnder) && !seenUnder, "nothing covers it, and the mark goes");

    require(dx::coverName(L"C:\\Folder\\tool.exe", L"SomeClass") == L"tool.exe" &&
        dx::coverName(L"tool.exe", L"SomeClass") == L"tool.exe" && dx::coverName(L"", L"SomeClass") == L"SomeClass",
        "the log takes the file name alone, or else the class");
    std::vector<HWND> named;
    require(dx::firstCover(named, front.window) && !dx::firstCover(named, front.window) &&
        dx::firstCover(named, behind.window) && !dx::firstCover(named, front.window), "each window is named once");
    for (int i = 3; i < 40; ++i) require(dx::firstCover(named, reinterpret_cast<HWND>(static_cast<INT_PTR>(i))), "new");
    require(named.size() == 32, "the names kept are not without end");
}

// A widget put against the right or lower edge is rounded from DIP, which can take it a pixel past the work area
// that a maximized window fills. It is hidden all the same.
void checkWidgetRounding() {
    const auto maximized = [](const RECT& work) {
        dx::CoverWindow window;
        window.bounds = work;
        window.maximized = true;
        return std::vector<dx::CoverWindow>{window};
    };
    HWND seen{};
    // A 2560 by 1528 work area at 150% takes it to 2561 and 1529.
    const RECT screen{0, 0, 2560, 1528};
    const SIZE whole = dx::widgetRoom(screen, 144);
    const RECT corner = dx::widgetPixels(screen, {whole.cx - 240, whole.cy - 112, whole.cx, whole.cy}, 144);
    require(corner.right == 2561 && corner.bottom == 1529, "the rounding this is about");
    require(dx::widgetCover(corner, 144, maximized(screen), seen) != nullptr,
        "a widget in the corner at 150% is hidden by a maximized window");
    for (const UINT scale : {96u, 120u, 144u, 168u, 192u, 250u, 288u}) {
        for (LONG extent = 799; extent <= 2600; ++extent) {
            const RECT work{-extent, 40, 0, 40 + extent}; // Also on a display left of the primary one.
            const SIZE room = dx::widgetRoom(work, scale);
            const RECT box = dx::widgetPixels(work, {room.cx - 240, room.cy - 112, room.cx, room.cy}, scale);
            require(dx::widgetCover(box, scale, maximized(work), seen) != nullptr,
                ("at the lower right corner: " + std::to_string(extent) + " at " + std::to_string(scale)).c_str());
        }
    }
    // No more than the rounding is let through, and only at those two edges.
    const RECT work{0, 0, 2560, 1528};
    const auto hidden = [&](const RECT& box) { return dx::widgetCover(box, 144, maximized(work), seen) != nullptr; };
    require(!hidden({2201, 100, 2562, 220}) && !hidden({100, 1361, 340, 1530}),
        "two pixels past the right or lower edge shows");
    require(!hidden({-1, 100, 239, 220}) && !hidden({100, -1, 340, 119}), "a pixel past the left or upper edge shows");
}

int wmain(int argc, wchar_t** argv) {
    // As the app: the edges of windows and of monitors are compared in pixels.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (argc == 3 && std::wstring_view(argv[1]) == L"--show") return show(argv[2]);
    checkRule();
    checkUnderDesktop();
    checkCoverMarks();
    checkWidgetRounding();
    checkRead();
    checkKinds();
    checkMinimized();
    checkListed();
    std::puts("window event checks passed");
    return 0;
}
