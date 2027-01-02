// The built-in widgets: where they stand, and that each has a window of its own. The desktop is a window that is
// never shown to the user, so nothing of the test appears on it.
#include "desktop/wallpaper.h"
#include "desktop/widget.h"
#include "graphics/design.h"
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
constexpr auto mediaAt = static_cast<size_t>(dx::BuiltInWidget::media);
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
    struct Arranged { bool automatic; int corner; bool visible; };
    std::vector<Arranged> some{{true, 1, true}, {true, 1, false}, {true, 1, true}};
    dx::leaveWidgetCorner(some[0], some);
    require(!some[0].automatic && some[1].automatic && !some[2].automatic, "one that is not shown has no place to stay at");
}
void checkSizes() {
    using S = dx::WidgetSize;
    for (const auto kind : {K::clock, K::weather, K::stats, K::media}) {
        for (const auto size : {S::standard, S::compact, S::wide, S::large}) {
            const SIZE has = dx::builtInWidgetSize(kind, size, 96);
            require(dx::nearestWidgetSize(kind, has) == size, "a size is not the nearest to itself");
        }
        require(dx::nearestWidgetSize(kind, {-50, -50}) != S::large && dx::nearestWidgetSize(kind, {4000, 4000}) == S::large,
            "drawn far too small or large");
    }
    require(dx::nearestWidgetSize(K::clock, {300, 260}) == S::large && dx::nearestWidgetSize(K::clock, {300, 180}) == S::wide,
        "between two sizes");
    require(dx::nextWidgetSize(S::compact, false) == S::compact && dx::nextWidgetSize(S::compact, true) == S::standard &&
        dx::nextWidgetSize(S::standard, true) == S::wide && dx::nextWidgetSize(S::wide, true) == S::large &&
        dx::nextWidgetSize(S::large, true) == S::large && dx::nextWidgetSize(S::large, false) == S::wide, "stepping through the sizes");

    // Each corner keeps its edge whatever the widths, and starts another column when the display is too low.
    const RECT screen{0, 0, 1280, 797};
    for (int corner = 0; corner < 4; ++corner) {
        const bool right = corner & dx::widgetCornerRight;
        const auto mixed = dx::stackWidgets(screen, 96, {{K::clock, corner, S::compact}, {K::weather, corner, S::wide}, {K::stats, corner}});
        for (const auto& box : mixed)
            require(right ? box.right == 1280 - 24 : box.left == 24, "a width moved a widget off its edge");
        const auto all = dx::stackWidgets(screen, 96, {{K::clock, corner, S::large}, {K::weather, corner, S::large}, {K::stats, corner, S::large}});
        for (size_t i = 0; i < all.size(); ++i) {
            require(inside(screen, all[i]), "a large widget left the display");
            for (size_t j = 0; j < i; ++j) require(apart(all[i], all[j]), "large widgets overlap");
        }
        require(all[0].left == all[1].left && (right ? all[2].right == all[0].left - 12 : all[2].left == all[0].right + 12),
            "the second column");
        require(corner & dx::widgetCornerTop ? all[2].top == all[0].top : all[2].bottom == all[1].bottom, "the second column's end");
    }
}
dx::Forecast sampleForecast() {
    dx::Forecast result;
    result.place = L"白石 · 宮城県";
    result.current = L"晴れ時々くもり -1°";
    result.condition = L"晴れ時々くもり";
    result.observation = {-1, 2, {}, {}};
    for (int i = 0; i < 8; ++i) result.hours.push_back({L"1" + std::to_wstring(i) + L":00", {i - 3, i * 10, {}, {}}});
    for (int i = 0; i < 7; ++i) result.days.push_back({L"2026-12-" + std::to_wstring(25 + i), 5 + i, -2, 71, 10});
    return result;
}
std::deque<int> sampleHistory() {
    std::deque<int> result;
    for (int i = 0; i < 90; ++i) result.push_back((i * 37) % 101);
    return result;
}
std::shared_ptr<const dx::WidgetImage> sampleArtwork() {
    auto art = std::make_shared<dx::WidgetImage>();
    art->width = 64;
    art->height = 64;
    art->pixels.resize(64 * 64);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x)
        art->pixels[static_cast<size_t>(y) * 64 + static_cast<size_t>(x)] =
            0xFF000000u | static_cast<DWORD>(60 + x * 2) << 16 | static_cast<DWORD>(90 + y * 2) << 8 | 210u;
    return art;
}
dx::MediaWidgetInput sampleMedia(bool playing = true, bool timeline = true) {
    dx::MediaWidgetInput input;
    input.active = true;
    input.playing = playing;
    input.canPrevious = input.canToggle = input.canNext = true;
    input.hasTimeline = timeline;
    input.position = 83LL * 10000000LL;
    input.length = 225LL * 10000000LL;
    input.title = L"Midnight City";
    input.artist = L"M83";
    input.source = L"Spotify";
    input.artId = 1;
    input.art = sampleArtwork();
    return input;
}
void checkContents() {
    using S = dx::WidgetSize;
    const auto month = [](WORD year, WORD number, WORD day, WORD name) {
        SYSTEMTIME now{year, number, name, day, 9, 5, 0, 0};
        return dx::clockContent(S::large, now);
    };
    auto clock = month(2026, 12, 29, 2); // A Tuesday; the 1st was one too.
    require(clock.lines[0] == L"09:05" && clock.first == 2 && clock.length == 31 && clock.today == 29, "December");
    require(clock.lines[1].find(L"29") != std::wstring::npos && !clock.lines[2].empty(), "the day and its name");
    clock = month(2027, 2, 1, 1);
    require(clock.first == 1 && clock.length == 28, "February");
    clock = month(2028, 2, 29, 2);
    require(clock.first == 2 && clock.length == 29, "a leap year");
    const auto week = dx::clockContent(S::wide, SYSTEMTIME{2026, 12, 2, 29, 9, 5, 0, 0});
    require(week.lines.size() == 10 && week.lines[3] == L"27" && week.lines[8] == L"—" && !week.length, "the week at the end of a month");

    const auto forecast = sampleForecast();
    auto weather = dx::weatherContent(S::standard, forecast);
    require(weather.lines == dx::WidgetLines{L"晴れ時々くもり -1°"} && weather.hours.empty(), "the standard weather");
    weather = dx::weatherContent(S::compact, forecast);
    require(weather.lines == dx::WidgetLines{L"白石 · 宮城県", L"-1°", L"晴れ時々くもり", L"最高 5°  最低 -2°"} &&
        weather.hours.empty() && weather.days.empty(), "the small weather");
    weather = dx::weatherContent(S::large, forecast);
    require(weather.hours.size() == dx::widgetHours && weather.days.size() == dx::widgetDays &&
        weather.days[0] == std::array<std::wstring, 3>{L"25 (金)", L"雪", L"5° / -2°"} && weather.hours[1][1] == L"—", "the large weather");
    weather = dx::weatherContent(S::large, {});
    require(weather.lines == dx::WidgetLines{L"天気", L"—", L"未取得", L""} && weather.days.empty(), "before the first forecast");

    // Only what a size shows makes it be drawn again.
    const auto history = sampleHistory();
    require(dx::statsContent(S::standard, 12, 43, history).lines == dx::WidgetLines{L"CPU 12%   RAM 43%"}, "the standard figures");
    require(dx::statsContent(S::compact, 12, 43, history) == dx::statsContent(S::compact, 12, 43, {}), "the small figures have no history");
    const auto wide = dx::statsContent(S::wide, -1, 43, history).history;
    require(wide.size() == dx::widgetWideHistory && wide.back() == history.back() &&
        dx::statsContent(S::large, 12, 43, history).history.size() == 90 && dx::statsContent(S::large, -1, -1, {}).history.empty(), "the history");

    const auto idle = dx::mediaContent(S::standard, {});
    require(idle.media && !idle.media->active && !idle.media->playing && !idle.media->hasTimeline, "idle media");
    const auto active = dx::mediaContent(S::wide, sampleMedia());
    require(active.media && active.media->active && active.media->playing && active.media->hasTimeline &&
        active.media->elapsed == L"1:23" && active.media->duration == L"3:45" && active.media->source == L"Spotify" &&
        active.lines[0] == L"Midnight City" && active.lines[1] == L"M83" && active.media->art, "active media");
    const auto compactMedia = dx::mediaContent(S::compact, sampleMedia());
    require(compactMedia.media && compactMedia.media->hasTimeline && compactMedia.media->elapsed.empty(), "compact media omits time labels");
    auto albumInput = sampleMedia();
    albumInput.album = L"Hurry Up, We're Dreaming";
    const auto hiddenAlbum = dx::mediaContent(S::large, albumInput);
    require(hiddenAlbum.media && hiddenAlbum.media->album.empty() && !hiddenAlbum.media->leftAlign,
        "album hidden and centered by default");
    albumInput.showAlbum = true;
    albumInput.leftAlign = true;
    const auto shownAlbum = dx::mediaContent(S::large, albumInput);
    require(shownAlbum.media && shownAlbum.media->album == L"Hurry Up, We're Dreaming" && shownAlbum.media->leftAlign,
        "album shown and left-align kept");
    require(dx::mediaWidgetButtons(S::compact, true).size() == 1 && dx::mediaWidgetButtons(S::standard, true).size() == 3 &&
        dx::mediaWidgetButtons(S::wide, true).size() == 3 && dx::mediaWidgetButtons(S::large, true).size() == 3 &&
        dx::mediaWidgetButtons(S::compact, true, true).size() == 3 &&
        dx::mediaWidgetButtons(S::wide, true, true).size() == 3 &&
        dx::mediaWidgetButtons(S::wide, false).empty(), "media transport buttons");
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
    return {host.pictures(L"clock-1"), host.pictures(L"weather-1"), host.pictures(L"stats-1"), host.pictures(L"media-1")};
}

const dx::WidgetLines clockLines{L"19:12", L"2026年12月29日", L"27", L"28", L"29", L"30", L"31", L"—", L"—"};
dx::WidgetLines linesOf(size_t kind) {
    return kind == clockAt ? clockLines :
        kind == weatherAt ? dx::WidgetLines{L"晴れ 21°"} :
        kind == statsAt ? dx::WidgetLines{L"CPU 12%   RAM 43%"} :
        dx::WidgetLines{L"Midnight City", L"M83"};
}
// The finished picture: whole, with soft edges, and clear where the desktop has to show.
void checkPictures() {
    for (const UINT dpi : {96u, 120u, 144u, 192u}) for (size_t kind = 0; kind < dx::builtInWidgetCount; ++kind) {
        const SIZE size{dx::dip(dx::builtInWidgetWidth, dpi), dx::dip(dx::builtInWidgetHeights[kind], dpi)};
        const auto draw = [&](bool transparent, const dx::WidgetLines& lines) {
            auto picture = dx::drawWidget({static_cast<dx::BuiltInWidget>(kind), dpi, transparent ? dx::WidgetLook::clear : dx::WidgetLook::card, {}, {}}, size, {lines});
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

// The other sizes: whole, and with nothing of their texts and bars cut off at the edge.
void checkSizedPictures() {
    using S = dx::WidgetSize;
    const auto history = sampleHistory();
    const SYSTEMTIME now{2026, 8, 1, 31, 23, 58, 0, 0}; // A month that takes six rows.
    for (const UINT dpi : {96u, 120u, 144u, 192u}) for (const auto size : {S::compact, S::wide, S::large})
        for (const auto kind : {K::clock, K::weather, K::stats, K::media}) {
            const auto content = kind == K::clock ? dx::clockContent(size, now) : kind == K::weather ?
                dx::weatherContent(size, sampleForecast()) : kind == K::stats ? dx::statsContent(size, 100, 43, history) :
                dx::mediaContent(size, sampleMedia());
            const SIZE box = dx::builtInWidgetSize(kind, size, dpi);
            const auto card = dx::drawWidget({kind, dpi, {}, {}, size}, box, content), blank = dx::drawWidget({kind, dpi, {}, {}, size}, box, {});
            const auto clear = dx::drawWidget({kind, dpi, dx::WidgetLook::clear, {}, size}, box, content);
            require(card && blank && clear, "no picture of a size");
            int changed{}, solid{};
            for (LONG i = 0; i < box.cx * box.cy; ++i) {
                changed += card->pixels[i] != blank->pixels[i];
                solid += clear->pixels[i] >> 24 > 200;
                const DWORD alpha = clear->pixels[i] >> 24;
                require((clear->pixels[i] >> 16 & 255) <= alpha && (clear->pixels[i] >> 8 & 255) <= alpha &&
                    (clear->pixels[i] & 255) <= alpha, "a pixel is brighter than it is opaque");
            }
            require(changed > 100 && solid > 50, "a size shows nothing");
            require(card->pixels[box.cy / 2 * box.cx + box.cx / 2] >> 24 == 255 && !(card->pixels[0] >> 24), "the card of a size");
            for (LONG x = 0; x < box.cx; ++x)
                require(!(clear->pixels[x] >> 24) && !(clear->pixels[(box.cy - 1) * box.cx + x] >> 24), "a size reaches the upper or lower edge");
            for (LONG y = 0; y < box.cy; ++y)
                require(!(clear->pixels[y * box.cx] >> 24) && !(clear->pixels[(y + 1) * box.cx - 1] >> 24), "a size reaches the side");
        }
}

// The looks: a card of its own colour in which the text can be read, whatever the accent.
void checkLooks() {
    using L = dx::WidgetLook;
    const SIZE box = dx::builtInWidgetSize(K::clock, dx::WidgetSize::compact, 96);
    const auto content = dx::clockContent(dx::WidgetSize::compact, SYSTEMTIME{2026, 12, 2, 29, 9, 5, 0, 0});
    const auto middle = [&](L look, COLORREF accent) {
        const auto picture = dx::drawWidget({K::clock, 96, look, {}, dx::WidgetSize::compact, accent}, box, content);
        require(picture && *picture, "no picture of a look");
        const DWORD pixel = picture->pixels[6 * box.cx + box.cx / 2]; // Above the text.
        require(look == L::clear ? !(pixel >> 24) : pixel >> 24 == 255, "the card of a look");
        return RGB(pixel >> 16 & 255, pixel >> 8 & 255, pixel & 255);
    };
    require(middle(L::card, 0) == dx::ui::night.base && middle(L::light, 0) == dx::ui::day.base, "the dark and the light card");
    middle(L::clear, 0);
    for (const COLORREF accent : {RGB(255, 235, 60), RGB(22, 106, 82), RGB(0, 0, 0), RGB(255, 255, 255), RGB(220, 40, 60)})
        require(dx::ui::contrast(middle(L::accent, accent), RGB(255, 255, 255)) >= 5.4, "white cannot be read on the accent");
    auto coverInput = sampleMedia();
    coverInput.cover = true;
    const auto coverMedia = dx::mediaContent(dx::WidgetSize::large, coverInput);
    const SIZE coverBox = dx::builtInWidgetSize(K::media, dx::WidgetSize::large, 96);
    const auto coverPic = dx::drawWidget({K::media, 96, L::card, {}, dx::WidgetSize::large}, coverBox, coverMedia);
    require(coverPic && *coverPic && coverPic->pixels[coverBox.cy / 2 * coverBox.cx + coverBox.cx / 2] >> 24 == 255 &&
        !(coverPic->pixels[0] >> 24), "the cover look of media");
}

void checkWindows() {
    dx::WidgetHost host;
    require(host.needsTick(), "the first tick would not show the widgets after the start");
    struct Setting { bool shown{}, transparent{}; int corner{}, opacity{94}; std::wstring text; std::optional<dx::WidgetItem::Spot> spot; dx::WidgetSize size{}; };
    std::array<Setting, 3> set{};
    dx::WidgetItems more; // On top of those.
    const auto show = [&](UINT dpi = 96, const wchar_t* face = L"") {
        dx::WidgetItems items;
        for (size_t i = 0; i < set.size(); ++i) if (set[i].shown)
            items.push_back({std::wstring(dx::builtInWidgetNames[i]) + L"-1", static_cast<K>(i), set[i].transparent ? dx::WidgetLook::clear : dx::WidgetLook::card, set[i].opacity,
                set[i].corner, set[i].spot, {{set[i].text}}, set[i].size});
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
    require(drawn(host) == Pictures{1, 1, 1, 0}, "each widget is drawn once before it appears");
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
    more.push_back({L"clock-2", K::clock, {}, 94, 1, {}, {}, {}});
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

    // Another size is another picture in the same window.
    set[weatherAt].size = dx::WidgetSize::compact;
    require(show(144, L"Yu Gothic UI") && after(2, 5, 3) && windowOf(L"天気ウィジェット") == weather &&
        dx::width(host.areas()[1]) == dx::dip(148, 144), "another size");
    set[weatherAt].size = {};
    require(show(144, L"Yu Gothic UI") && after(2, 6, 3), "the standard size again");

    // Hidden while others stand in for them, and back with the same windows and pictures.
    host.conceal();
    for (const auto window : {clock, weather, stats})
        require(IsWindow(window) && !(GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE), "concealing left one or lost its window");
    require(host.needsTick(), "those that stand in need the tick");
    require(show(144, L"Yu Gothic UI") && after(2, 6, 3) && windowOf(L"時計ウィジェット") == clock &&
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

    // Media widget ticks only while playing with a timeline.
    const auto showMedia = [&](const dx::MediaWidgetInput& input) {
        dx::WidgetItem item{L"media-1", K::media};
        item.content = dx::mediaContent(dx::WidgetSize::standard, input);
        return host.update(display, 96, {item});
    };
    require(showMedia(sampleMedia(true, true)) && windowOf(L"メディアウィジェット") && host.needsTick(), "playing media needs tick");
    require(showMedia(sampleMedia(false, true)) && !host.needsTick(), "paused media does not tick");
    require(showMedia(sampleMedia(true, false)) && !host.needsTick(), "untimed media does not tick");
    require(showMedia({}) && !host.needsTick(), "idle media does not tick");
    host.clear();

    // Two in a stack: only the one in front is given. The other one comes in its place, and the first has no window then.
    const RECT place{display.left + 300, display.top + 200, display.left + 300 + dx::builtInWidgetWidth, display.top + 400};
    const auto only = [&](const wchar_t* id, dx::BuiltInWidget kind, const std::optional<dx::WidgetContrast>& contrast = {}) {
        dx::WidgetItem item{id, kind};
        item.spot = dx::WidgetItem::Spot{place, 96};
        item.content = kind == K::stats ? dx::statsContent({}, 12, 43, {}) : dx::WidgetContent{};
        return host.update(display, 96, {item}, {}, {}, contrast);
    };
    require(only(L"clock-1", K::clock) && host.spot(L"clock-1") && !host.spot(L"stats-1"), "the one in front");
    require(only(L"stats-1", K::stats) && !windowOf(L"時計ウィジェット") && !host.spot(L"clock-1") && host.areas().size() == 1,
        "the one behind is still there");
    const auto spot = host.spot(L"stats-1");
    require(spot && EqualRect(&spot->box, &place) && spot->dpi == 96, "the next one stands elsewhere");
    // A high-contrast scheme is a reason to draw, and so are other colours of it. The same ones are not.
    require(host.pictures(L"stats-1") == 1, "drawn more than once");
    const dx::WidgetContrast dark{RGB(255, 255, 255), RGB(0, 0, 0), RGB(0, 255, 255), RGB(0, 0, 0)};
    require(only(L"stats-1", K::stats, dark) && host.pictures(L"stats-1") == 2 && only(L"stats-1", K::stats, dark) &&
        host.pictures(L"stats-1") == 2 && only(L"stats-1", K::stats) && host.pictures(L"stats-1") == 3, "a high-contrast scheme");
    host.clear();
    DestroyWindow(desktop);
}
}

int main() {
    ULONG_PTR graphics{};
    const Gdiplus::GdiplusStartupInput input;
    require(Gdiplus::GdiplusStartup(&graphics, &input, nullptr) == Gdiplus::Ok, "GDI+");
    checkStack();
    checkLeaving();
    checkSizes();
    checkContents();
    checkSizedPictures();
    checkLooks();
    checkPictures();
    checkWindows();
    std::puts("built-in widgets passed");
}
