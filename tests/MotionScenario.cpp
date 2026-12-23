// The shared movements, the pictures that move, and the colours that text has to stand out from.
#include "graphics/design.h"
#include "graphics/motion.h"
#include "graphics/motion_stage.h"

#include <cstdio>
#include <stdexcept>
#include <string>

using namespace dx::ui;

namespace {
void require(bool condition, const std::string& what) {
    if (!condition) throw std::runtime_error(what);
}

void springs() {
    // The same way whatever the refresh rate, and never past the target.
    for (const double step : {1000. / 30, 1000. / 60, 1000. / 144}) {
        motion::Spring page;
        page.rest(0);
        double time = 0, last = 0;
        while (time < 1000) {
            const double at = page.advance(1000, step, motion::pageRate);
            require(at >= last - 1e-9 && at <= 1000 + 1e-9, "a spring moves one way and stops at the target");
            last = at;
            time += step;
            if (!page.active) break;
        }
        require(!page.active && page.position == 1000 && time < 600, "a page is still well within a second");
    }
    motion::Spring coarse, fine;
    coarse.rest(0); fine.rest(0);
    coarse.advance(500, 100, motion::pageRate);
    for (int i = 0; i < 100; ++i) fine.advance(500, 1, motion::pageRate);
    require(std::abs(coarse.position - fine.position) < 1e-6, "the frames do not change the way");

    // Turned round on the way, it goes on from where it is and slows down before it comes back.
    motion::Spring turned;
    turned.rest(0);
    turned.advance(1000, 80, motion::pageRate);
    const double at = turned.position, speed = turned.velocity;
    require(at > 0 && speed > 0, "under way");
    turned.advance(0, 1, motion::pageRate);
    require(turned.position > at - 1 && turned.velocity < speed, "no jump when the target changes");
    motion::Spring thrown;
    thrown.release(-200, -2);
    require(thrown.active && thrown.advance(-1000, 16, motion::pageRate) < -200, "keeps the speed of the hand");
}

void ends() {
    require(motion::beyond(0, 800) == 0 && motion::beyond(10, 0) == 0, "nothing at the end itself");
    double last = 0;
    for (int distance = 50; distance <= 5000; distance += 50) {
        const double shown = motion::beyond(distance, 800);
        require(shown > last && shown < distance && shown < 400, "follows less and less");
        require(motion::beyond(-distance, 800) == -shown, "the same at both ends");
        last = shown;
    }
    require(motion::settle(0) == 0 && motion::settle(1) == 1 && motion::settle(.5) > ease(.5), "settles longer");
    require(motion::press < motion::hover && motion::hover < motion::change && motion::change < motion::open &&
        motion::open < motion::stage && motion::close < motion::open && motion::stageOut < motion::stage,
        "often is short, leaving is quicker");
}

void pixels() {
    require(transparentPixel(0x000000, 0xffffff) == 0, "nothing drawn is transparent");
    require(transparentPixel(0x123456, 0x123456) == 0xff123456, "an opaque pixel stays as it is");
    // Half of red over each ground.
    require(transparentPixel(0x800000, 0xff7f7f) == 0x80800000, "a half transparent pixel is premultiplied");
    // Rounding must not leave a colour stronger than its alpha.
    require(transparentPixel(0x050000, 0xfffdfd) >> 24 >= (transparentPixel(0x050000, 0xfffdfd) >> 16 & 255), "valid premultiplied");
    std::vector<DWORD> picture(40 * 20);
    const bool drawn = paintTransparent(picture.data(), 40, 20, [](HDC dc, COLORREF) {
        fill(dc, {10, 5, 30, 15}, RGB(10, 200, 30));
    });
    require(drawn && picture[0] == 0 && picture[10 * 40 + 20] == 0xff0ac81e, "what GDI draws keeps its colour and nothing else");
}

void colours() {
    for (const auto* theme : {&night, &day}) {
        const std::string name = theme == &night ? "dark " : "light ";
        for (const auto under : {theme->base, theme->card, theme->sidebar, theme->raised}) {
            require(contrast(theme->text, under) >= 7, name + "text");
            require(contrast(theme->quiet, under) >= 4.5, name + "quiet text");
            require(contrast(theme->accent, under) >= 4.5, name + "accent");
        }
    }
    require(std::abs(contrast(RGB(0, 0, 0), RGB(255, 255, 255)) - 21) < .01, "black on white");
    require(innerRadius(panelRadius, space::m) == cardRadius && innerRadius(8, 20) == 4, "nested corners share a centre");
    for (const int gap : {space::xs, space::s, space::m, space::l, space::xl, space::xxl, space::huge})
        require(gap % 4 == 0, "distances are steps of four");
}

// Where the desktop is composed, the pictures can be shown, moved, emptied and shown again.
void stage() {
    const HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -4000, 0, 200, 100,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(owner != nullptr, "owner window");
    const auto handles = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    const auto windows = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    for (int round = 0; round < 3; ++round) {
        MotionStage stage;
        require(!stage.active() && stage.add(10, 10, [](HDC, DWORD*, int, int) { return true; }) == -1, "needs to be opened");
        if (!stage.open(owner, {-4000, 0, -3800, 100})) {
            std::puts("stage skipped: no composition here");
            break;
        }
        const auto paint = [](HDC, DWORD* pixels, int w, int h) { std::fill_n(pixels, w * h, 0x80800000); return true; };
        const int first = stage.add(100, 50, paint), second = stage.add(20, 20, paint);
        require(first == 0 && second == 1, "layers");
        require(stage.add(10, 10, [](HDC, DWORD*, int, int) { return false; }) == -1, "a picture that failed is left out");
        require(stage.clip(first, RECT{0, 0, 50, 50}) && stage.clip(first, std::nullopt), "clip");
        require(stage.place(first, {10, 10, 1.5, 1.5, .5}) && stage.commit(), "moved");
        require(stage.remove(second) && !stage.place(second, {}) && stage.place(first, {}) && stage.commit(), "numbers hold");
        stage.close();
        require(!stage.active() && !stage.commit(), "closed");
    }
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    require(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= handles + 4 &&
        GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) <= windows + 4, "nothing is left behind");
    DestroyWindow(owner);
}
}

int main() {
    try {
        springs();
        ends();
        pixels();
        colours();
        stage();
        releaseResources();
        std::puts("motion ok");
        return 0;
    } catch (const std::exception& error) {
        std::printf("FAILED: %s\n", error.what());
        return 1;
    }
}
