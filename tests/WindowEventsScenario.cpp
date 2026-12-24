// Which events of other programs' windows make Luardex look at all windows again. The windows are real ones;
// another process shows the one that has to be in the list, as a program's own windows never are.
#include "desktop/window_tracker.h"

#include <cstdio>
#include <cstdlib>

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

// The other program: shows one titled window until its event is set.
int show(const wchar_t* eventName) {
    const HANDLE done = OpenEventW(SYNCHRONIZE, FALSE, eventName);
    if (!done) return 2;
    make(listedTitle, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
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
    for (int i = 0; i < 500 && !listed; ++i) {
        Sleep(20);
        tracker.refresh();
        for (const auto& entry : tracker.entries()) if (entry.title == listedTitle) listed = entry.hwnd;
    }
    const bool renamed = listed && tracker.concerns(EVENT_OBJECT_NAMECHANGE, listed);
    const bool hidden = listed && tracker.concerns(EVENT_OBJECT_HIDE, listed);
    SetEvent(done);
    WaitForSingleObject(other.hProcess, 10000);
    CloseHandle(other.hThread); CloseHandle(other.hProcess); CloseHandle(done);
    require(listed != nullptr, "the window of another program was not listed");
    require(!renamed, "a listed window that changes its title made the list be built again");
    require(hidden, "a listed window that went was missed");
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--show") return show(argv[2]);
    checkKinds();
    checkListed();
    std::puts("window event checks passed");
    return 0;
}
