#include "graphics/crossfade.h"
#include "graphics/glass.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <psapi.h>

// The image that fades over a window, at the size of a 4K launcher. The times are printed, not checked: they
// depend on the machine.
namespace {
using namespace dx;
using namespace dx::ui;

void require(bool condition, const char* message) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}
size_t privateBytes() {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
    return memory.PrivateUsage;
}
double since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
struct Window {
    HWND handle{};
    Window(int width, int height) {
        // Nearly transparent, and it never takes the focus: a test must not cover the screen of the user.
        handle = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"Static", L"",
            WS_POPUP, 0, 0, width, height, nullptr, nullptr, instance(), nullptr);
        require(handle && SetLayeredWindowAttributes(handle, 0, 1, LWA_ALPHA), "could not create the window");
        ShowWindow(handle, SW_SHOWNOACTIVATE);
        UpdateWindow(handle);
        RECT bounds{};
        require(GetWindowRect(handle, &bounds) && bounds.right - bounds.left == width && bounds.bottom - bounds.top == height,
            "the window did not get its size");
    }
    ~Window() { DestroyWindow(handle); }
};

void checkSize(int width, int height) {
    const Window window(width, height);
    const auto before = privateBytes();
    Crossfade fade;
    auto start = std::chrono::steady_clock::now();
    require(fade.capture(window.handle, 0) && fade.active(), "a window of this size gets no fade");
    const double capture = since(start);
    const auto held = privateBytes();
    double longest = 0, total = 0;
    constexpr int frames = 30;
    for (int frame = 0; frame < frames; ++frame) {
        start = std::chrono::steady_clock::now();
        // At most 1/255 of the picture: enough to go through the whole path without being seen.
        require(fade.show(frame % 2 ? .004 : .002), "a frame of the fade could not be shown");
        const double taken = since(start);
        total += taken;
        longest = std::max(longest, taken);
    }
    fade.reset();
    require(!fade.active(), "the image stays after the fade");
    std::printf("%dx%d: capture %.1f ms, frame %.2f ms (longest %.2f ms), image %.1f MiB\n", width, height, capture,
        total / frames, longest, static_cast<double>(held - std::min(before, held)) / (1024 * 1024));
}
}

int main() {
    checkSize(2560, 1440);
    checkSize(3840, 2160);
    {
        const Window window(7680, 4320);
        Crossfade fade;
        require(!fade.capture(window.handle, 0) && !fade.active(), "an image past the limit is refused");
    }
    std::puts("crossfade OK");
    return 0;
}
