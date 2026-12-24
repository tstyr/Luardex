// The GPU device of the video wallpaper, made on another thread at start-up. A computer without a GPU, as in CI,
// makes none: that is said in the same way, and open() tries again.
#include "desktop/wallpaper.h"

#include <cstdio>
#include <cstdlib>

namespace dx {
void log(std::wstring_view) {}
}
namespace {
constexpr UINT ready = WM_APP + 1;
void require(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}
HWND owner() {
    const HWND window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "could not create a window");
    return window;
}
template<class F> bool until(F done) {
    for (const auto end = GetTickCount64() + 20000; GetTickCount64() < end; Sleep(5)) if (done()) return true;
    return false;
}
}

int main() {
    using dx::Wallpaper;
    MSG message{};
    const HWND window = owner();
    {
        Wallpaper wallpaper(window);
        require(!wallpaper.prepared(), "nothing was asked for");
        require(wallpaper.prepare(ready), "no thread");
        require(until([&] { return PeekMessageW(&message, window, ready, ready, PM_REMOVE) != FALSE; }), "the message did not come");
        require(until([&] { return wallpaper.prepared(); }), "the message came, the device did not");
        // A file that is not there costs nothing: what was prepared is let go of.
        require(!wallpaper.open(L"Z:\\nothing\\here.mp4", RECT{0, 0, 100, 100}), "opened a file that is not there");
        require(!wallpaper.prepared() && !wallpaper.active(), "something stayed behind");
    }
    // The message gets lost: prepared() says it all the same.
    const HWND gone = owner();
    DestroyWindow(gone);
    {
        Wallpaper wallpaper(gone);
        require(wallpaper.prepare(ready), "no thread for the second");
        require(until([&] { return wallpaper.prepared(); }), "not told without the message");
    }
    // Closed, and gone, while the device is still being made.
    for (int run = 0; run < 3; ++run) {
        Wallpaper wallpaper(window);
        require(wallpaper.prepare(ready), "no thread for the third");
        if (run == 1) wallpaper.close();
        if (run == 1) require(!wallpaper.prepared(), "closed, and still prepared");
        if (run == 2) require(wallpaper.prepare(ready), "not prepared twice");
    }
    std::puts("ok");
}
