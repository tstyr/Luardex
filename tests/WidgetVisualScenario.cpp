// The pictures of the built-in widgets: that every word can be read on what is really under it, in each look, weather, size
// and scale, that the marks say what the numbers do, and that nothing is left behind. With a directory as its argument it
// also writes what it drew there, to be looked at.
#include "desktop/widget_picture.h"
#include "graphics/design.h"
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <objidl.h>
#include <gdiplus.h>

namespace {
using K = dx::BuiltInWidget;
using S = dx::WidgetSize;
using L = dx::WidgetLook;
using W = dx::WeatherCondition;
using I = dx::WidgetInk;
constexpr std::array kinds{K::clock, K::weather, K::stats};
constexpr std::array sizes{S::standard, S::compact, S::wide, S::large};
constexpr std::array looks{L::card, L::light, L::accent, L::clear};
constexpr std::array<UINT, 3> scales{96, 144, 192};
constexpr std::array weathers{W::clear, W::partlyCloudy, W::cloudy, W::rain, W::snow, W::storm, W::fog};
// Those of Windows itself: the dark one and the white one.
constexpr dx::WidgetContrast dark{RGB(255, 255, 255), RGB(0, 0, 0), RGB(26, 235, 255), RGB(0, 0, 0)};
constexpr dx::WidgetContrast white{RGB(0, 0, 0), RGB(255, 255, 255), RGB(55, 0, 110), RGB(255, 255, 255)};

std::wstring at; // What is looked at, for a message.
void require(bool value, const char* what) {
    if (value) return;
    std::fprintf(stderr, "failed: %s (%ls)\n", what, at.c_str());
    std::exit(1);
}
COLORREF colour(DWORD pixel) { return RGB(pixel >> 16 & 255, pixel >> 8 & 255, pixel & 255); }

dx::WidgetContent content(K kind, S size, W weather = W::partlyCloudy, bool night = false) {
    if (kind == K::clock) return dx::clockContent(size, SYSTEMTIME{2026, 12, 4, 31, 21, 47, 0, 0});
    if (kind == K::stats) {
        std::deque<int> cpu;
        for (int i = 0; i < 90; ++i) cpu.push_back(20 + (i * 37 % 23) + (i > 60 ? 30 : 0));
        return dx::statsContent(size, 42, 68, cpu);
    }
    dx::Forecast sky;
    sky.current = L"晴れ時々くもり 23°";
    sky.place = L"東京";
    sky.condition = L"晴れ時々くもり";
    sky.observation.temperature = 23;
    const auto code = [](W which) {
        for (int value = 0; value < 100; ++value) if (dx::weatherCondition(value) == which) return value;
        return 0;
    };
    sky.observation.code = code(weather);
    sky.observation.daylight = !night;
    for (size_t i = 0; i < dx::widgetHours; ++i) {
        dx::HourlyWeather hour{};
        hour.time = std::to_wstring(15 + i) + L":00";
        hour.reading.code = code(weathers[i % weathers.size()]);
        hour.reading.temperature = 22 - static_cast<int>(i);
        hour.reading.daylight = i < 3;
        sky.hours.push_back(hour);
    }
    for (size_t i = 0; i < dx::widgetDays; ++i) {
        dx::DailyWeather day{};
        day.date = L"2026-12-0" + std::to_wstring(i + 1);
        day.code = code(weathers[(i + 1) % weathers.size()]);
        day.high = 25 - static_cast<int>(i) * 2;
        day.low = 14 - static_cast<int>(i * 3 % 5) * 2;
        sky.days.push_back(day);
    }
    return dx::weatherContent(size, sky);
}

// The card as it was drawn: a column that no word or mark reaches, row by row.
void checkReadable(const dx::WidgetStyle& style, const dx::WidgetContent& what, const std::vector<I>& words) {
    const SIZE box = dx::builtInWidgetSize(style.kind, style.size, style.dpi);
    const auto picture = dx::drawWidget(style, box, what);
    require(picture && *picture, "nothing was drawn");
    const auto inks = dx::widgetInks(style, what);
    const int column = dx::dip(6, style.dpi), corner = dx::dip(dx::ui::widgetRadius, style.dpi);
    for (int y = corner; y < box.cy - corner; ++y) {
        const DWORD pixel = picture->pixels[y * box.cx + column];
        require(pixel >> 24 == 255, "the card has a hole");
        for (const auto word : words) require(dx::ui::contrast(inks.of(word), colour(pixel)) >= 4.5, "a word cannot be read");
    }
    require(dx::ui::contrast(inks.of(I::onPill), inks.of(I::pill)) >= 4.5, "the number of today cannot be read");
    // It is written in that ink, and not only said to be.
    const COLORREF text = inks.of(I::text);
    size_t found{};
    for (size_t i = 0; i < static_cast<size_t>(box.cx) * static_cast<size_t>(box.cy); ++i) found += colour(picture->pixels[i]) == text;
    require(found > 8, "nothing is written in the ink of the text");
}
void checkCards() {
    const std::vector<I> words{I::text, I::quiet, I::accent, I::sunday, I::saturday};
    const auto each = [&](dx::WidgetStyle style, const wchar_t* name) {
        at = std::to_wstring(static_cast<int>(style.kind)) + L"/" + std::to_wstring(static_cast<int>(style.size)) + L"/" +
            std::to_wstring(style.dpi) + L"/" + name;
        if (style.kind != K::weather) { checkReadable(style, content(style.kind, style.size), words); return; }
        for (const auto weather : weathers) for (const bool night : {false, true}) {
            // The sky is the same in each size, so that the others need no more than one of them.
            if (style.size != S::standard && weather != W::snow) continue;
            const auto what = content(style.kind, style.size, weather, night);
            require(what.sky.condition == weather && what.sky.night == night, "the weather is not that of the forecast");
            checkReadable(style, what, words);
        }
    };
    for (const auto kind : kinds) for (const auto size : sizes) for (const auto dpi : scales) {
        each({kind, dpi, L::card, {}, size}, L"dark");
        each({kind, dpi, L::light, {}, size}, L"light");
        for (const COLORREF accent : {RGB(255, 235, 60), RGB(0, 120, 212), RGB(255, 255, 255)})
            each({kind, dpi, L::accent, {}, size, accent}, L"accent");
        for (const auto look : {L::card, L::clear}) {
            each({kind, dpi, look, {}, size, 0, dark}, L"high contrast, black");
            each({kind, dpi, look, {}, size, 0, white}, L"high contrast, white");
        }
    }
}
// Only the colours of the scheme, but for the edges that are smoothed between two of them.
void checkContrastScheme() {
    for (const auto kind : kinds) for (const auto size : sizes) {
        at = std::to_wstring(static_cast<int>(kind)) + L"/" + std::to_wstring(static_cast<int>(size));
        const dx::WidgetStyle style{kind, 192, L::accent, {}, size, RGB(200, 30, 90), dark};
        const SIZE box = dx::builtInWidgetSize(kind, size, 192);
        const auto picture = dx::drawWidget(style, box, content(kind, size));
        require(picture && *picture, "nothing was drawn");
        size_t own{};
        const size_t all = static_cast<size_t>(box.cx) * static_cast<size_t>(box.cy);
        for (size_t i = 0; i < all; ++i) {
            const COLORREF pixel = colour(picture->pixels[i]);
            for (const COLORREF known : {dark.text, dark.base, dark.fill, dark.onFill}) if (pixel == known) { ++own; break; }
        }
        require(own > all * 9 / 10, "a colour that is not of the scheme");
        const DWORD edge = picture->pixels[static_cast<size_t>(box.cx / 2)];
        require(colour(edge) == dark.text, "the card has no edge");
    }
}
size_t count(const dx::ui::DibCanvas& picture, SIZE box, COLORREF ink, RECT area) {
    size_t found{};
    for (LONG y = std::max(0L, area.top); y < std::min(box.cy, area.bottom); ++y)
        for (LONG x = std::max(0L, area.left); x < std::min(box.cx, area.right); ++x) found += colour(picture.pixels[y * box.cx + x]) == ink;
    return found;
}
void checkMarks() {
    at = L"marks";
    // The widgets of plugins write in the colours of the theme on the same face.
    for (const bool light : {false, true}) {
        const auto& theme = light ? dx::ui::day : dx::ui::night;
        for (const COLORREF ink : {theme.text, theme.quiet, theme.accent})
            require(dx::ui::contrast(ink, dx::ui::widgetShade(theme.base, light)) >= 4.5, "a plugin's words cannot be read");
    }
    // More of a ring is filled for more load, nothing for none or for an unknown one.
    const SIZE box = dx::builtInWidgetSize(K::stats, S::compact, 192);
    const RECT all{0, 0, box.cx, box.cy};
    const dx::WidgetStyle stats{K::stats, 192, L::card, {}, S::compact};
    size_t before{};
    for (const int load : {-1, 0, 10, 50, 90, 100}) {
        const auto what = dx::statsContent(S::compact, load, -1, {});
        const auto picture = dx::drawWidget(stats, box, what);
        require(picture && *picture, "nothing was drawn");
        const size_t filled = count(*picture, box, dx::widgetInks(stats, what).of(I::first), all);
        require(load <= 0 ? filled == 0 : filled > before, "a ring does not tell the load");
        before = filled;
    }
    // Today, and no other day, lies on a disc. In a week and in a month.
    for (const auto size : {S::standard, S::wide, S::large}) for (const WORD day : {WORD{1}, WORD{15}, WORD{31}}) {
        SYSTEMTIME now{2026, 12, static_cast<WORD>((2 + day - 1) % 7), day, 9, 5, 0, 0};
        const auto what = dx::clockContent(size, now);
        const SIZE clock = dx::builtInWidgetSize(K::clock, size, 192);
        const dx::WidgetStyle style{K::clock, 192, L::card, {}, size};
        const auto picture = dx::drawWidget(style, clock, what);
        require(picture && *picture, "nothing was drawn");
        const COLORREF pill = dx::widgetInks(style, what).of(I::pill);
        LONG left = clock.cx, right = 0, top = clock.cy, bottom = 0;
        for (LONG y = 0; y < clock.cy; ++y) for (LONG x = 0; x < clock.cx; ++x) if (colour(picture->pixels[y * clock.cx + x]) == pill) {
            left = std::min(left, x); right = std::max(right, x); top = std::min(top, y); bottom = std::max(bottom, y);
        }
        require(right - left >= 44 && right - left <= 48 && bottom - top >= 44 && bottom - top <= 48, "today is not in one round disc");
        const int each = dx::dip(size == S::standard ? 32 : 40, 192), first = dx::dip(size == S::standard ? 9 : 16, 192);
        const LONG middle = first + now.wDayOfWeek * each + each / 2;
        require(std::abs((left + right) / 2 - middle) <= 2, "the disc is not in the column of today");
    }
    // The signs of the weather differ from each other, and each is there.
    std::vector<std::vector<DWORD>> seen;
    for (const auto weather : weathers) {
        const dx::ui::DibCanvas canvas(96, 96);
        require(static_cast<bool>(canvas), "no memory");
        const RECT area{0, 0, 96, 96};
        dx::ui::fill(canvas.dc, area, RGB(0, 0, 0));
        dx::ui::weatherGlyph(canvas.dc, weather, false, area, RGB(255, 255, 255));
        GdiFlush();
        std::vector<DWORD> pixels(canvas.pixels, canvas.pixels + 96 * 96);
        require(std::ranges::count_if(pixels, [](DWORD pixel) { return pixel & 255; }) > 1200, "a sign of the weather is not there");
        for (size_t i = 0; i < 96; ++i) require(!(pixels[i] & 255) && !(pixels[95 * 96 + i] & 255) && !(pixels[i * 96] & 255) &&
            !(pixels[i * 96 + 95] & 255), "a sign of the weather is cut off");
        require(std::ranges::find(seen, pixels) == seen.end(), "two kinds of weather have the same sign");
        seen.push_back(std::move(pixels));
    }
    // Areas and numbers that hold nothing are no reason to fail.
    const dx::ui::DibCanvas tiny(4, 4);
    for (const RECT area : {RECT{}, RECT{0, 0, 1, 1}, RECT{3, 3, 0, 0}, RECT{0, 0, 4, 4}}) {
        dx::ui::widgetSurface(tiny.dc, area, 22, 0, 0, 0, 0, false);
        dx::ui::widgetSurface(tiny.dc, area, 22, 0, 0, 0, 0, true);
        dx::ui::weatherGlyph(tiny.dc, W::storm, true, area, 0);
        for (const double value : {-1., 0., .5, 2., std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
            dx::ui::ringGauge(tiny.dc, area, value, 0, 0, 3);
            dx::ui::tempRangeBar(tiny.dc, area, value, 1, 0, 0, 0);
            dx::ui::tempRangeBar(tiny.dc, area, 0, value, 0, 0, 0);
            const std::array values{value, .5, value};
            dx::ui::areaSparkline(tiny.dc, area, values, 0, 2);
        }
        dx::ui::areaSparkline(tiny.dc, area, {}, 0, 2);
    }
}
// Without a card: over a bright, a dark and a busy wallpaper there is always something darker or brighter right beside a word.
void checkClear() {
    for (const auto kind : kinds) for (const auto size : sizes) for (const auto dpi : scales) {
        at = L"clear " + std::to_wstring(static_cast<int>(kind)) + L"/" + std::to_wstring(static_cast<int>(size)) + L"/" + std::to_wstring(dpi);
        const SIZE box = dx::builtInWidgetSize(kind, size, dpi);
        const auto picture = dx::drawWidget({kind, dpi, L::clear, {}, size}, box, content(kind, size));
        require(picture && *picture, "nothing was drawn");
        size_t solid{}, shadowed{};
        const int reach = dx::dip(3, dpi);
        for (LONG y = 0; y < box.cy; ++y) for (LONG x = 0; x < box.cx; ++x) {
            const DWORD pixel = picture->pixels[y * box.cx + x], alpha = pixel >> 24;
            require((pixel >> 16 & 255) <= alpha && (pixel >> 8 & 255) <= alpha && (pixel & 255) <= alpha, "not premultiplied");
            if (!x || !y || x == box.cx - 1 || y == box.cy - 1) require(!alpha, "it reaches the edge");
            // White on a white wallpaper: what is around it has to be the darker one.
            const auto bright = [&](LONG u, LONG v) {
                const DWORD there = picture->pixels[v * box.cx + u];
                return there >> 24 >= 250 && (there >> 8 & 255) >= 190;
            };
            if (!bright(x, y) || bright(x - 1, y) && bright(x + 1, y) && bright(x, y - 1) && bright(x, y + 1)) continue; // Not within a cloud.
            ++solid;
            DWORD least = 255;
            for (LONG v = std::max(0L, y - reach); v <= std::min(box.cy - 1, y + reach); ++v)
                for (LONG u = std::max(0L, x - reach); u <= std::min(box.cx - 1, x + reach); ++u) {
                    const DWORD near_ = picture->pixels[v * box.cx + u];
                    least = std::min(least, (near_ >> 8 & 255) + 255 - (near_ >> 24)); // Green, over white.
                }
            shadowed += least < 150;
        }
        require(solid > 40, "nothing bright is written");
        require(shadowed * 10 > solid * 9, "a word has no shadow on a bright wallpaper");
    }
}
void checkNothingLeft() {
    at = L"objects";
    const auto draw = [] {
        for (const auto kind : kinds) for (const auto look : looks) {
            const auto picture = dx::drawWidget({kind, 96, look, {}, S::large, RGB(0, 120, 212)}, dx::builtInWidgetSize(kind, S::large, 96),
                content(kind, S::large));
            require(picture && *picture, "nothing was drawn");
        }
    };
    draw();
    const DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    for (int i = 0; i < 12; ++i) draw();
    require(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= before + 2, "objects of GDI are left behind");
}

// One sheet for each look: all kinds in all sizes over something like a wallpaper.
bool save(const dx::ui::DibCanvas& sheet, SIZE box, const std::wstring& path) {
    Gdiplus::Bitmap image(box.cx, box.cy, box.cx * 4, PixelFormat32bppRGB, reinterpret_cast<BYTE*>(sheet.pixels));
    constexpr CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    return image.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
}
void put(const dx::ui::DibCanvas& sheet, SIZE box, const dx::ui::DibCanvas& picture, SIZE size, int left, int top) {
    for (int y = 0; y < size.cy; ++y) for (int x = 0; x < size.cx; ++x) {
        if (left + x >= box.cx || top + y >= box.cy) continue;
        const DWORD over = picture.pixels[y * size.cx + x], under = sheet.pixels[(top + y) * box.cx + left + x], open = 255 - (over >> 24);
        const auto part = [&](int shift) { return std::min<DWORD>(255, (over >> shift & 255) + (under >> shift & 255) * open / 255) << shift; };
        sheet.pixels[(top + y) * box.cx + left + x] = part(16) | part(8) | part(0);
    }
}
void write(const std::wstring& directory) {
    constexpr UINT dpi = 144;
    const auto px = [](int value) { return dx::dip(value, dpi); };
    struct Sheet { const wchar_t* name; L look; std::optional<dx::WidgetContrast> contrast; bool bright; };
    const Sheet sheets[]{{L"card", L::card, {}, false}, {L"light", L::light, {}, true}, {L"accent", L::accent, {}, false},
        {L"clear-dark", L::clear, {}, false}, {L"clear-bright", L::clear, {}, true}, {L"contrast-black", L::card, dark, false},
        {L"contrast-white", L::card, white, true}};
    for (const auto& each : sheets) {
        const SIZE box{px(1000), px(1010)};
        const dx::ui::DibCanvas sheet(box.cx, box.cy);
        require(static_cast<bool>(sheet), "no memory for a sheet");
        dx::ui::shadedCard(sheet.dc, {-60, -60, box.cx + 60, box.cy + 60}, 1, each.bright ? RGB(250, 246, 236) : RGB(70, 40, 90),
            each.bright ? RGB(200, 222, 240) : RGB(16, 60, 84));
        GdiFlush();
        for (size_t kind = 0; kind < kinds.size(); ++kind) {
            const int left = 16 + static_cast<int>(kind) * 330;
            int top = 16;
            for (const auto size : {S::standard, S::compact, S::wide, S::large}) {
                const SIZE has = dx::builtInWidgetSize(kinds[kind], size, dpi);
                const auto picture = dx::drawWidget({kinds[kind], dpi, each.look, {}, size, RGB(0, 120, 212), each.contrast}, has,
                    content(kinds[kind], size));
                require(picture && *picture, "nothing was drawn");
                put(sheet, box, *picture, has, px(left), px(top));
                top += MulDiv(has.cy, 96, dpi) + 14;
            }
        }
        require(save(sheet, box, directory + L"\\widgets-" + each.name + L".png"), "a sheet could not be written");
    }
    // Every sky, by day and by night.
    for (const auto look : {L::card, L::light, L::accent}) {
        const SIZE box{px(1100), px(330)};
        const dx::ui::DibCanvas sheet(box.cx, box.cy);
        require(static_cast<bool>(sheet), "no memory for a sheet");
        dx::ui::fill(sheet.dc, {0, 0, box.cx, box.cy}, RGB(110, 120, 130));
        GdiFlush();
        const SIZE has = dx::builtInWidgetSize(K::weather, S::compact, dpi);
        for (size_t i = 0; i < weathers.size(); ++i) for (const bool night : {false, true}) {
            const auto picture = dx::drawWidget({K::weather, dpi, look, {}, S::compact, RGB(0, 120, 212)}, has,
                content(K::weather, S::compact, weathers[i], night));
            require(picture && *picture, "nothing was drawn");
            put(sheet, box, *picture, has, px(8 + static_cast<int>(i) * 156), px(night ? 168 : 8));
        }
        require(save(sheet, box, directory + L"\\sky-" + std::to_wstring(static_cast<int>(look)) + L".png"), "a sheet could not be written");
    }
}
}

int wmain(int count, wchar_t** arguments) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ULONG_PTR token{};
    Gdiplus::GdiplusStartupInput input;
    require(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok, "GDI+");
    if (count > 1) write(arguments[1]);
    checkCards();
    checkContrastScheme();
    checkMarks();
    checkClear();
    checkNothingLeft();
    std::puts("widget pictures passed");
}
