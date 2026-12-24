// The shared movements, the pictures that move, and the colours that text has to stand out from.
#include "app/tool/launcher_icons.h"
#include "graphics/design.h"
#include "graphics/motion.h"
#include "graphics/motion_stage.h"

#include <cstdio>
#include <dwmapi.h>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>

using namespace dx::ui;

namespace {
void require(bool condition, const std::string& what) {
    if (!condition) throw std::runtime_error(what);
}

// A movement waits for a program that is busy, and keeps to the time while the frames come as they should.
void clocks() {
    using std::chrono::milliseconds, std::chrono::duration, std::chrono::steady_clock, std::chrono::duration_cast;
    const steady_clock::time_point begin{milliseconds{5000}};
    for (const int hz : {30, 32, 60, 144}) {
        motion::Clock clock;
        clock.start(begin);
        double age = 0;
        for (int frame = 1; frame <= hz; ++frame)
            age = clock.age(begin + duration_cast<steady_clock::duration>(duration<double>(double(frame) / hz)));
        require(std::abs(age - 1000) < .01, "a second is a second at every refresh rate");
    }
    motion::Clock held;
    held.start(begin);
    require(held.age(begin + milliseconds{113}) == motion::longestStep, "painting before the first frame is not part of the movement");
    require(std::abs(held.age(begin + milliseconds{129}) - motion::longestStep - 16) < .01, "and it goes on from there");
    require(std::abs(held.age(begin + milliseconds{100}) - motion::longestStep - 16) < .01, "time does not run backwards");
    held.start(begin);
    require(held.age(begin) == 0, "started again");
    // Every frame late: the movement takes longer by the longest wait and no more.
    motion::Clock slow;
    slow.start(begin);
    double age = 0;
    for (int frame = 1; frame <= 6; ++frame) age = slow.age(begin + milliseconds{100 * frame});
    require(std::abs(age - (600 - motion::longestWait)) < .01, "a slow computer does not draw a movement out");
    require(std::abs(slow.step(begin + milliseconds{700}) - 100) < .01, "the time counts in full from then on");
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

    // Not even when it is thrown hard close to the end, or at the end itself.
    for (const auto& [from, thrownAt] : {std::pair{800., 8.}, std::pair{950., 4.}, std::pair{1000., 5.}, std::pair{1200., -9.}}) {
        for (const double step : {1000. / 30, 1000. / 144}) {
            motion::Spring hard;
            hard.release(from, thrownAt);
            double last = from;
            for (double time = 0; time < 1000 && hard.active; time += step) {
                const double next = hard.advance(1000, step, motion::pageRate);
                require(from <= 1000 ? next >= last - 1e-9 && next <= 1000 + 1e-9 : next <= last + 1e-9 && next >= 1000 - 1e-9,
                    "a hard throw stops at the target");
                last = next;
            }
            require(!hard.active && hard.position == 1000, "and is still within a second");
        }
    }
    // A speed that was measured over no time does not keep the clock running.
    const double none = std::numeric_limits<double>::quiet_NaN(), endless = std::numeric_limits<double>::infinity();
    for (const double broken : {none, endless, -endless}) {
        motion::Spring spring;
        spring.release(10, broken);
        require(spring.advance(500, 16, motion::pageRate) == 500 && !spring.active, "a broken speed ends at the target");
        spring.release(broken, 1);
        require(spring.advance(500, 16, motion::pageRate) == 500 && !spring.active, "a broken place ends at the target");
        spring.release(10, 1);
        require(spring.advance(broken, 16, motion::pageRate) == 10 && !spring.active, "a broken target stays where it is");
        spring.release(10, 1);
        require(std::isfinite(spring.advance(500, broken, motion::pageRate)), "a broken clock");
    }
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
        motion::open < motion::stage && motion::close < motion::open && motion::stageOut < motion::stage &&
        motion::stageOut < motion::show,
        "often is short, leaving is quicker");
    // The rows of the launcher: one after the other, all of them there at the end.
    constexpr double delay = static_cast<double>(motion::showRow) / motion::show;
    for (const int count : {1, 2, 5}) {
        for (int row = 0; row < count; ++row) {
            require(motion::rowProgress(0, row, count, delay) == 0 && motion::rowProgress(1, row, count, delay) > .999,
                "a row starts below and ends in its place");
            require(row == 0 || motion::rowProgress(.4, row, count, delay) < motion::rowProgress(.4, row - 1, count, delay),
                "a row follows the one above");
        }
    }
    require(motion::rowProgress(.5, 9, 10, .2) >= 0 && motion::rowProgress(1, 9, 10, .2) <= 1, "too many rows stay within bounds");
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

// An icon that a loader brings between the two drawings of a picture must not reach only the second of them.
void lateIcons() {
    using dx::launcher::HeldIcons;
    const auto icon = std::make_shared<const dx::DockImages::Image>();
    HeldIcons held;
    HeldIcons::Picture store;
    int asked = 0;
    const auto look = [&] { ++asked; return store; };
    // The sign for a missing icon is grey and small, the icon red and large. `other` comes or goes after the first drawing.
    const auto paint = [&](bool hold, HeldIcons::Picture other) {
        std::vector<DWORD> picture(40 * 20);
        std::optional<HeldIcons::Hold> holding;
        if (hold) holding.emplace(held);
        require(paintTransparent(picture.data(), 40, 20, [&](HDC dc, COLORREF) {
            if (held.find(L"app", look)) fill(dc, {5, 2, 35, 18}, RGB(200, 30, 30));
            else fill(dc, {15, 8, 25, 12}, RGB(128, 128, 128));
            store = other;
        }), "a picture with an icon is painted");
        return picture;
    };
    const auto at = [](const std::vector<DWORD>& picture, int x, int y) { return picture[static_cast<size_t>(y) * 40 + x]; };
    store = nullptr;
    require(at(paint(false, icon), 8, 4) >> 24 == 255 - 30, "without a hold a late icon leaves a dark shape");
    store = nullptr; asked = 0;
    const auto missing = paint(true, icon);
    require(asked == 1 && at(missing, 8, 4) == 0 && at(missing, 20, 10) == 0xff808080, "a late icon waits for the next picture");
    const auto there = paint(true, nullptr);
    require(asked == 2 && at(there, 8, 4) == 0xffc81e1e, "the next picture has it, also where the store lets go of it meanwhile");
    require(!held.find(L"app", look), "nothing is held afterwards");
    store = icon;
    {
        const HeldIcons::Hold outer(held);
        { const HeldIcons::Hold inner(held); held.find(L"app", look); }
        store = nullptr;
        require(held.find(L"app", look) == icon && !held.find(L"other", look), "the outer hold keeps each target for itself");
    }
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
    // What is turned on is told from its card, and a white knob from it, in every accent.
    for (const auto accent : {night.accent, RGB(143, 201, 199), RGB(238, 200, 137), RGB(196, 188, 246), RGB(200, 200, 200), RGB(20, 20, 90)}) {
        const auto fill = strong(accent, night.card);
        require(contrast(fill, night.card) >= 3 && contrast(RGB(255, 255, 255), fill) >= 3, "a switch that is on, in a dark theme");
        require(contrast(strong(accent, day.card), day.card) >= 3, "a switch that is on, in a light theme");
    }
    require(readable(night.quiet, night.text, night.card) == night.quiet, "a colour that can be read stays as it is");
    const auto under = mix(night.card, night.text, .3);
    require(contrast(readable(night.quiet, night.text, under), under) >= 4.5, "and moves only as far as it has to otherwise");
    require(innerRadius(panelRadius, space::m) == cardRadius && innerRadius(8, 20) == 4, "nested corners share a centre");
    for (const int gap : {space::xs, space::s, space::m, space::l, space::xl, space::xxl, space::huge})
        require(gap % 4 == 0, "distances are steps of four");
}

// The colour of a pixel of the stage as the compositor shows it, or nothing where that cannot be read.
std::optional<COLORREF> shownPixel(HWND window, int x, int y) {
    RECT area{};
    GetClientRect(window, &area);
    const auto screen = GetDC(nullptr);
    const auto dc = CreateCompatibleDC(screen);
    const auto bitmap = CreateCompatibleBitmap(screen, area.right, area.bottom);
    const auto previous = SelectObject(dc, bitmap);
    std::optional<COLORREF> color;
    if (PrintWindow(window, dc, 2 /* PW_RENDERFULLCONTENT */)) color = GetPixel(dc, x, y);
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    return color;
}

void order(HWND owner) {
    MotionStage stage;
    if (!stage.open(owner, {-4000, 0, -3800, 100})) return;
    const auto paint = [](DWORD color) {
        return [color](HDC, DWORD* pixels, int w, int h) { std::fill_n(pixels, w * h, color); return true; };
    };
    require(stage.add(60, 60, paint(0xffff0000)) == 0 && stage.add(60, 60, paint(0xff0000ff), {30, 0}) == 1 && stage.commit(), "two layers");
    // Of this thread: another copy of the test may run next to it.
    HWND window{};
    EnumThreadWindows(GetCurrentThreadId(), [](HWND one, LPARAM found) -> BOOL {
        wchar_t name[64]{};
        GetClassNameW(one, name, 64);
        if (wcscmp(name, L"DesktopExtension.MotionStage")) return TRUE;
        *reinterpret_cast<HWND*>(found) = one;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&window));
    std::optional<COLORREF> below;
    for (int i = 0; i < 30 && below != RGB(255, 0, 0); ++i) { DwmFlush(); below = shownPixel(window, 10, 30); }
    if (below != RGB(255, 0, 0)) { std::puts("order skipped: the pictures cannot be read here"); return; }
    require(shownPixel(window, 45, 30) == RGB(0, 0, 255), "a later picture lies above the earlier ones");
    require(stage.remove(1) && shownPixel(window, 75, 30) == RGB(0, 0, 255), "a removed picture stays until the commit");
    require(stage.commit(), "removed");
    std::optional<COLORREF> left;
    for (int i = 0; i < 30 && left != RGB(255, 0, 0); ++i) { DwmFlush(); left = shownPixel(window, 45, 30); }
    require(left == RGB(255, 0, 0), "and is gone after it");
}

void orphan() {
    const HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -4000, 0, 200, 100,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    MotionStage stage;
    const bool open = owner && stage.open(owner, {-4000, 0, -3800, 100});
    DestroyWindow(owner);
    require(!open || (!stage.commit() && !stage.active()), "a stage without its owner closes");
}

// Where the desktop is composed, the pictures can be shown, moved, emptied and shown again.
void stage() {
    const HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -4000, 0, 200, 100,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(owner != nullptr, "owner window");
    order(owner);
    orphan();
    DWORD handles = 0, windows = 0;
    // The first rounds fill what the system keeps for the next ones.
    for (int round = 0; round < 24; ++round) {
        if (round == 4) {
            handles = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            windows = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        }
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
        DWORD process{};
        GetWindowThreadProcessId(GetForegroundWindow(), &process);
        require(process != GetCurrentProcessId(), "the stage does not take the focus");
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    require(!windows || (GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= handles + 4 &&
        GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) <= windows + 4), "nothing is left behind");
    DestroyWindow(owner);
}
}

int main() {
    try {
        springs();
        clocks();
        ends();
        pixels();
        lateIcons();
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
