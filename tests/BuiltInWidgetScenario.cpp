// The built-in widgets: where they stand, and that each has a window of its own. The desktop is a window that is
// never shown to the user, so nothing of the test appears on it.
#include "desktop/wallpaper.h"
#include "desktop/widget.h"
#include "services/widget_placement.h"
#include <cstdio>
#include <cstdlib>
#include <objidl.h>
#include <gdiplus.h>

namespace {
HWND desktop{}; // Null while there is none, as before Explorer has started.
int attached{};
void require(bool value, const char* what) {
    if (value) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}
}
namespace dx {
void log(std::wstring_view text) { std::printf("log: %ls\n", std::wstring(text).c_str()); }
// In place of the one that looks for Explorer.
HWND DesktopHost::attach(HWND child, RECT box, HWND after) {
    if (!desktop || !SetParent(child, desktop)) return nullptr;
    ++attached;
    POINT origin{box.left, box.top};
    ScreenToClient(desktop, &origin);
    return SetWindowPos(child, after, origin.x, origin.y, width(box), height(box), SWP_NOACTIVATE) ? desktop : nullptr;
}
}

namespace {
constexpr auto clockAt = static_cast<size_t>(dx::BuiltInWidget::clock);
constexpr auto weatherAt = static_cast<size_t>(dx::BuiltInWidget::weather);
constexpr auto statsAt = static_cast<size_t>(dx::BuiltInWidget::stats);
constexpr RECT display{-20000, -20000, -18080, -18920}; // 1920 x 1080, away from every screen.

bool inside(const RECT& outer, const RECT& box) {
    return box.left >= outer.left && box.top >= outer.top && box.right <= outer.right && box.bottom <= outer.bottom;
}
bool apart(const RECT& a, const RECT& b) {
    RECT both{};
    return !IntersectRect(&both, &a, &b);
}

using K = dx::BuiltInWidget;
void checkLeaving() {
    struct Draft { bool automatic; int corner; };
    std::vector<Draft> all{{true, 1}, {true, 2}, {true, 1}, {false, 1}};
    dx::leaveWidgetCorner(all[0], all);
    require(!all[0].automatic && all[1].automatic && !all[2].automatic, "those of the corner stay, the rest is left alone");
    std::vector<Draft> moved{{false, 1}, {true, 1}};
    dx::leaveWidgetCorner(moved[0], moved);
    require(moved[1].automatic, "one that had left its corner took another along");
}
void checkStack() {
    for (const UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto px = [&](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
        const RECT screen{100, 50, 100 + px(1920), 50 + px(1080)};
        for (int corner = 0; corner < 4; ++corner) {
            const auto all = dx::stackWidgets(screen, dpi, {{K::clock, corner}, {K::weather, corner}, {K::stats, corner}});
            for (const auto& box : all) require(inside(screen, box), "a widget left the display");
            require(all[clockAt].bottom + px(dx::builtInWidgetGap) == all[weatherAt].top &&
                all[weatherAt].bottom + px(dx::builtInWidgetGap) == all[statsAt].top, "one corner: order and gap");
            require(all[clockAt].left == all[statsAt].left &&
                (corner & dx::widgetCornerRight ? all[clockAt].right == screen.right - px(24) :
                    all[clockAt].left == screen.left + px(24)), "one corner: side");
            require(corner & dx::widgetCornerTop ? all[clockAt].top == screen.top + px(24) + px(44) :
                all[statsAt].bottom == screen.bottom - px(24) - px(49), "one corner: distance from the edge");
            // One that is off leaves no gap.
            const auto two = dx::stackWidgets(screen, dpi, {{K::clock, corner}, {K::stats, corner}});
            require(two[0].bottom + px(dx::builtInWidgetGap) == two[1].top,
                "a widget that is off left a gap");
        }
        // Each in a corner of its own stands as if it were alone.
        const auto spread = dx::stackWidgets(screen, dpi, {{K::clock, 0}, {K::weather, 1}, {K::stats, 3}});
        for (size_t i = 0; i < spread.size(); ++i) {
            const auto only = dx::stackWidgets(screen, dpi, {{static_cast<K>(i), i == 0 ? 0 : i == 1 ? 1 : 3}});
            require(EqualRect(&only[0], &spread[i]), "another corner moved a widget");
        }
        const auto twins = dx::stackWidgets(screen, dpi, {{K::clock, 3}, {K::clock, 3}});
        require(twins[0].bottom + px(dx::builtInWidgetGap) == twins[1].top, "two of a kind do not stand below each other");
    }
}

HWND windowOf(const wchar_t* name) { return FindWindowExW(desktop, nullptr, L"DesktopExtension.Widget", name); }
using Pictures = std::array<unsigned, dx::builtInWidgetCount>;
Pictures drawn(const dx::WidgetHost& host) {
    return {host.pictures(L"clock-1"), host.pictures(L"weather-1"), host.pictures(L"stats-1")};
}

const dx::WidgetLines clockLines{L"19:12", L"2026年12月29日", L"27", L"28", L"29", L"30", L"31", L"—", L"—"};
dx::WidgetLines linesOf(size_t kind) {
    return kind == clockAt ? clockLines : dx::WidgetLines{kind == weatherAt ? L"晴れ 21°" : L"CPU 12%   RAM 43%"};
}
// The finished picture: whole, with soft edges, and clear where the desktop has to show.
void checkPictures() {
    for (const UINT dpi : {96u, 120u, 144u, 192u}) for (size_t kind = 0; kind < dx::builtInWidgetCount; ++kind) {
        const SIZE size{dx::dip(dx::builtInWidgetWidth, dpi), dx::dip(dx::builtInWidgetHeights[kind], dpi)};
        const auto draw = [&](bool transparent, const dx::WidgetLines& lines) {
            auto picture = dx::drawWidget({static_cast<dx::BuiltInWidget>(kind), dpi, transparent, {}}, size, lines);
            require(picture && *picture, "no picture");
            for (LONG i = 0; i < size.cx * size.cy; ++i) {
                const DWORD pixel = picture->pixels[i], alpha = pixel >> 24;
                require((pixel >> 16 & 255) <= alpha && (pixel >> 8 & 255) <= alpha && (pixel & 255) <= alpha,
                    "a pixel is brighter than it is opaque");
            }
            return picture;
        };
        const auto alpha = [&](const dx::ui::DibCanvas& picture, LONG x, LONG y) { return picture.pixels[y * size.cx + x] >> 24; };
        const auto card = draw(false, linesOf(kind)), blank = draw(false, {});
        for (const LONG x : {0L, size.cx - 1}) for (const LONG y : {0L, size.cy - 1})
            require(!alpha(*card, x, y), "a corner of the card is not clear");
        require(alpha(*card, size.cx / 2, 0) == 255 && alpha(*card, 0, size.cy / 2) == 255 &&
            alpha(*card, size.cx - 1, size.cy / 2) == 255 && alpha(*card, size.cx / 2, size.cy - 1) == 255 &&
            alpha(*card, size.cx / 2, size.cy / 2) == 255, "the card is not whole");
        int soft{}, changed{};
        for (LONG i = 0; i < size.cx * size.cy; ++i) {
            soft += card->pixels[i] >> 24 && card->pixels[i] >> 24 < 255;
            changed += card->pixels[i] != blank->pixels[i];
        }
        require(soft >= 8, "the corners of the card are jagged");
        require(changed > 100, "the card has no text");

        const auto clear = draw(true, linesOf(kind));
        int open{}, solid{};
        soft = 0;
        for (LONG i = 0; i < size.cx * size.cy; ++i) {
            const DWORD of = clear->pixels[i] >> 24;
            open += !of; solid += of > 200; soft += of && of <= 200;
        }
        require(open > size.cx * size.cy / 2 && solid > 50 && soft > 100, "text without a card: background, text or soft edge");
        for (LONG x = 0; x < size.cx; ++x)
            require(!alpha(*clear, x, 0) && !alpha(*clear, x, size.cy - 1), "text without a card reaches the edge");
    }
    require(!dx::drawWidget({}, {0, 0}, {}), "a picture of nothing");
}

void checkWindows() {
    dx::WidgetHost host;
    require(host.needsTick(), "the first tick would not show the widgets after the start");
    struct Setting { bool shown{}, transparent{}; int corner{}, opacity{94}; std::wstring text; std::optional<dx::WidgetItem::Spot> spot; };
    std::array<Setting, 3> set{};
    dx::WidgetItems more; // On top of those.
    const auto show = [&](UINT dpi = 96, const wchar_t* face = L"") {
        dx::WidgetItems items;
        for (size_t i = 0; i < set.size(); ++i) if (set[i].shown)
            items.push_back({std::wstring(dx::builtInWidgetNames[i]) + L"-1", static_cast<K>(i), set[i].transparent, set[i].opacity,
                set[i].corner, set[i].spot, set[i].text});
        items.insert(items.end(), more.begin(), more.end());
        return host.update(display, dpi, items, face);
    };
    require(show() && !host.needsTick(), "widgets that are all off ask for every tick");
    // No desktop: the failure is told once and tried again later, not on every tick.
    set[clockAt].shown = true;
    require(!show(), "a missing desktop was not told");
    require(!host.needsTick() && show(), "a missing desktop is asked for all the time");

    desktop = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP | WS_CLIPCHILDREN,
        display.left, display.top, dx::width(display), dx::height(display), nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(desktop != nullptr, "desktop window");
    ShowWindow(desktop, SW_SHOWNOACTIVATE);
    host.relayout();
    set[clockAt] = {true, false, 1, 94, {}};
    set[weatherAt] = {true, true, 1, 50, L"晴れ 21°"};
    set[statsAt] = {true, false, 1, 80, L"CPU 1%   RAM 2%"};
    require(show(), "attach");
    const HWND clock = windowOf(L"時計ウィジェット"), weather = windowOf(L"天気ウィジェット"),
        stats = windowOf(L"システム情報ウィジェット");
    require(clock && weather && stats && clock != weather && weather != stats, "each widget has a window of its own");
    auto areas = host.areas();
    require(areas.size() == 3 && apart(areas[0], areas[1]) && apart(areas[1], areas[2]) && apart(areas[0], areas[2]),
        "widgets overlap");
    require(drawn(host) == Pictures{1, 1, 1}, "each widget is drawn once before it appears");
    for (const HWND window : {clock, weather, stats})
        require(IsWindowVisible(window) && !GetUpdateRect(window, nullptr, FALSE), "a widget waits to be painted");

    // New figures draw only the widget that shows them, and place nothing.
    const int before = attached;
    const auto start = drawn(host);
    const auto after = [&](unsigned clockTimes, unsigned weatherTimes, unsigned statsTimes) {
        const auto now = drawn(host); // The minute may pass during the test.
        return now[0] - start[0] - clockTimes <= 1 && now[1] - start[1] == weatherTimes && now[2] - start[2] == statsTimes;
    };
    require(show() && after(0, 0, 0), "drew although nothing had changed");
    set[statsAt].text = L"CPU 3%   RAM 4%";
    require(show() && after(0, 0, 1) && attached == before, "new figures disturbed another widget");
    // So does another look.
    set[weatherAt].opacity = 70;
    require(show() && after(0, 1, 1), "opacity");
    set[weatherAt].transparent = false;
    require(show() && after(0, 2, 1), "background");

    // Moving them neither draws them again nor takes them off the desktop for a moment.
    const auto old = areas;
    set[statsAt].corner = 2;
    require(show() && attached == before && after(0, 2, 1), "a move drew or attached a widget again");
    require(GetTopWindow(desktop) == stats, "a move changed what is above");
    areas = host.areas();
    require(areas[2].left == display.left + 24 && areas[2].top == display.top + 68, "the moved widget");
    require(areas[0].left == old[0].left && areas[0].top > old[0].top, "the rest closed the gap");

    // One with a place of its own leaves the stack, keeps its scale and its window, and can be one of two.
    set[weatherAt].spot = dx::WidgetItem::Spot{{display.left + 300, display.top + 400, display.left + 555, display.top + 487}, 96};
    more.push_back({L"clock-2", K::clock, false, 94, 1, {}, {}});
    require(show() && after(0, 2, 1) && windowOf(L"天気ウィジェット") == weather && windowOf(L"システム情報ウィジェット") == stats,
        "a place of its own drew or replaced a widget");
    areas = host.areas();
    require(areas.size() == 4 && EqualRect(&areas[1], &set[weatherAt].spot->box) && apart(areas[0], areas[3]) &&
        areas[0].bottom + dx::builtInWidgetGap == areas[3].top, "the place of its own, or the second clock");
    more.clear();
    set[weatherAt].spot.reset();
    require(show() && host.areas().size() == 3 && windowOf(L"時計ウィジェット") == clock, "removing the second clock took the first");
    require(attached == before + 1, "the second clock disturbed another widget");

    // After a change of the displays the desktop is looked for again; the pictures stay. Another scale needs new ones.
    host.relayout();
    require(show() && attached == before + 4 && after(0, 2, 1), "displays changed");
    require(show(144) && attached == before + 4 && after(1, 3, 2), "another scale");
    require(show(144, L"Yu Gothic UI") && after(2, 4, 3), "another face");

    // Hidden while others stand in for them, and back with the same windows and pictures.
    host.conceal();
    for (const auto window : {clock, weather, stats})
        require(IsWindow(window) && !(GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE), "concealing left one or lost its window");
    require(host.needsTick(), "those that stand in need the tick");
    require(show(144, L"Yu Gothic UI") && after(2, 4, 3) && windowOf(L"時計ウィジェット") == clock &&
        (GetWindowLongPtrW(clock, GWL_STYLE) & WS_VISIBLE), "back after arranging");

    // Only what is on screen and changes by itself asks for the tick.
    require(host.needsTick(), "CPU and RAM need the tick");
    set[statsAt].shown = false;
    set[clockAt].shown = false;
    require(show() && !windowOf(L"システム情報ウィジェット") && !windowOf(L"時計ウィジェット") &&
        windowOf(L"天気ウィジェット") == weather, "turning two off closed or kept the wrong windows");
    require(!host.needsTick(), "the weather alone asked for the tick");
    set[weatherAt].shown = false;
    require(show() && host.areas().empty() && !host.needsTick(), "all off");

    // Explorer takes its children along when it ends.
    set[weatherAt].shown = true;
    require(show() && !host.needsTick(), "weather back");
    DestroyWindow(windowOf(L"天気ウィジェット"));
    require(host.needsTick() && show() && host.areas().size() == 1, "a lost window did not come back");
    host.clear();
    require(host.areas().empty() && !host.needsTick(), "clear");
    DestroyWindow(desktop);
}
}

int main() {
    ULONG_PTR graphics{};
    const Gdiplus::GdiplusStartupInput input;
    require(Gdiplus::GdiplusStartup(&graphics, &input, nullptr) == Gdiplus::Ok, "GDI+");
    checkStack();
    checkLeaving();
    checkPictures();
    checkWindows();
    std::puts("built-in widgets passed");
}
