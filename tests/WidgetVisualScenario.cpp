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
constexpr std::array kinds{K::clock, K::weather, K::stats, K::media};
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
    if (kind == K::media) {
        auto art = std::make_shared<dx::WidgetImage>();
        art->width = 160;
        art->height = 160;
        art->pixels.resize(160 * 160);
        for (int y = 0; y < 160; ++y) for (int x = 0; x < 160; ++x) {
            // Vivid colourful cover with crisp geometric tower/burst detail so blur contrast is clearly visible.
            const double nx = (x - 80.0) / 80.0, ny = (y - 72.0) / 80.0;
            const bool tower = std::abs(x - 80) < 18 && y >= 52 && y <= 134;
            const bool spire = y >= 22 && y < 52 && std::abs(x - 80) * 30 < (y - 22) * 18;
            DWORD r = static_cast<DWORD>(std::clamp(40 + x * 210 / 159, 0, 255));
            DWORD g = static_cast<DWORD>(std::clamp(210 - std::abs(x - 75) * 2 + (159 - y) / 3, 25, 255));
            DWORD b = static_cast<DWORD>(std::clamp(235 - y * 130 / 159 + (x < 80 ? 20 : 0), 30, 255));
            if (tower) {
                const int stripe = (x - 62) * 5 / 36;
                constexpr COLORREF bands[] = {RGB(230, 56, 120), RGB(255, 165, 38), RGB(255, 232, 64), RGB(54, 210, 140), RGB(48, 154, 255)};
                const COLORREF c = bands[std::clamp(stripe, 0, 4)];
                r = GetRValue(c); g = GetGValue(c); b = GetBValue(c);
            } else if (spire) {
                r = 255; g = static_cast<DWORD>(90 + (y - 22) * 4); b = 70;
            } else if (nx * nx + ny * ny < 0.08) {
                r = 255; g = 250; b = 235;
            }
            art->pixels[static_cast<size_t>(y) * 160 + static_cast<size_t>(x)] = 0xFF000000u | r << 16 | g << 8 | b;
        }
        dx::MediaWidgetInput input;
        input.active = true;
        input.playing = true;
        input.canPrevious = input.canToggle = input.canNext = true;
        input.hasTimeline = true;
        input.position = 83LL * 10000000LL;
        input.length = 225LL * 10000000LL;
        input.title = L"Midnight City";
        input.artist = L"M83";
        input.album = L"Hurry Up, We're Dreaming";
        input.source = L"Spotify";
        input.artId = 1;
        input.art = art;
        return dx::mediaContent(size, input);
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
std::shared_ptr<dx::WidgetImage> pastelCoverArtwork() {
    auto art = std::make_shared<dx::WidgetImage>();
    art->width = 160;
    art->height = 160;
    art->pixels.resize(160 * 160);
    for (int y = 0; y < 160; ++y) for (int x = 0; x < 160; ++x) {
        // Pastel sky-blue top transitioning into luminous pink-lavender bottom with a glass-like orb in the middle.
        const double v = static_cast<double>(y) / 159.0;
        const double u = static_cast<double>(x) / 159.0;
        double r = 165.0 + (215.0 - 165.0) * v + 12.0 * (u - 0.5);
        double g = 205.0 + (140.0 - 205.0) * v - 10.0 * std::abs(u - 0.5);
        double b = 252.0 + (210.0 - 252.0) * v;
        const double dxOrb = u - 0.44, dyOrb = v - 0.42;
        const double dist = std::sqrt(dxOrb * dxOrb + dyOrb * dyOrb);
        if (dist < 0.19) {
            const double rim = std::clamp(dist / 0.19, 0.0, 1.0);
            const double spec = std::exp(-((u - 0.38) * (u - 0.38) + (v - 0.34) * (v - 0.34)) / 0.008);
            r = r * (0.86 + 0.14 * rim) + 48.0 * spec - 14.0 * rim * rim;
            g = g * (0.88 + 0.12 * rim) + 42.0 * spec - 8.0 * rim * rim;
            b = b * (0.94 + 0.06 * rim) + 28.0 * spec;
        }
        const double leafX = u - 0.60, leafY = v - 0.40;
        if (leafX * leafX * 2.8 + leafY * leafY < 0.006) {
            r = 112.0 + 40.0 * v; g = 148.0 + 20.0 * (1.0 - v); b = 62.0;
        }
        const DWORD pr = static_cast<DWORD>(std::clamp(std::lround(r), 0L, 255L));
        const DWORD pg = static_cast<DWORD>(std::clamp(std::lround(g), 0L, 255L));
        const DWORD pb = static_cast<DWORD>(std::clamp(std::lround(b), 0L, 255L));
        art->pixels[static_cast<size_t>(y) * 160 + static_cast<size_t>(x)] = 0xFF000000u | pr << 16 | pg << 8 | pb;
    }
    return art;
}
dx::MediaWidgetInput sampleMediaInput(const std::shared_ptr<const dx::WidgetImage>& art,
    const wchar_t* title = L"Part of me", const wchar_t* artist = L"Unity", const wchar_t* source = L"Spotify",
    bool playing = true, bool leftAlign = false, bool showAlbum = false, bool cover = true) {
    dx::MediaWidgetInput input;
    input.active = true;
    input.playing = playing;
    input.canPrevious = input.canToggle = input.canNext = true;
    input.hasTimeline = true;
    input.position = 83LL * 10000000LL;
    input.length = 225LL * 10000000LL;
    input.title = title;
    input.artist = artist;
    input.album = L"Hurry Up, We're Dreaming";
    input.leftAlign = leftAlign;
    input.showAlbum = showAlbum;
    input.cover = cover;
    input.source = source;
    input.artId = 1;
    input.art = art;
    return input;
}
void checkCoverStyle() {
    // Pastel sky-blue to pink-lavender cover: bottom must stay luminous and pink-tinted, not crushed to black.
    const auto pastelArt = pastelCoverArtwork();
    for (const auto size : sizes) for (const auto dpi : scales) {
        at = L"cover pastel " + std::to_wstring(static_cast<int>(size)) + L"/" + std::to_wstring(dpi);
        const SIZE box = dx::builtInWidgetSize(K::media, size, dpi);
        const auto pic = dx::drawWidget({K::media, dpi, L::card, {}, size}, box,
            dx::mediaContent(size, sampleMediaInput(pastelArt)));
        require(pic && *pic, "pastel cover not drawn");
        require(!(pic->pixels[0] >> 24) && pic->pixels[box.cy / 2 * box.cx + box.cx / 2] >> 24 == 255, "cover corner mask");
        const int col = dx::dip(6, dpi), bottomY = box.cy - dx::dip(28, dpi);
        const COLORREF bottomPx = colour(pic->pixels[bottomY * box.cx + col]);
        const int avg = (static_cast<int>(GetRValue(bottomPx)) + static_cast<int>(GetGValue(bottomPx)) +
            static_cast<int>(GetBValue(bottomPx))) / 3;
        require(avg >= 90, "pastel cover bottom was crushed to black");
        require(GetRValue(bottomPx) > GetGValue(bottomPx) && GetBValue(bottomPx) > GetGValue(bottomPx),
            "pastel cover bottom lost pink-lavender hue");
    }
    // Pure white cover: top remains bright while soft drop shadow + adaptive shade darken the area behind text.
    auto whiteArt = std::make_shared<dx::WidgetImage>();
    whiteArt->width = 64;
    whiteArt->height = 64;
    whiteArt->pixels.assign(64 * 64, 0xFFFFFFFFu);
    for (const auto size : {S::compact, S::large}) for (const auto dpi : scales) {
        at = L"cover white " + std::to_wstring(static_cast<int>(size)) + L"/" + std::to_wstring(dpi);
        const SIZE box = dx::builtInWidgetSize(K::media, size, dpi);
        const auto pic = dx::drawWidget({K::media, dpi, L::card, {}, size}, box,
            dx::mediaContent(size, sampleMediaInput(whiteArt, L"Midnight City", L"M83")));
        require(pic && *pic, "white cover not drawn");
        const int topY = dx::dip(20, dpi);
        const COLORREF topPx = colour(pic->pixels[topY * box.cx + box.cx / 2]);
        require(GetRValue(topPx) > 235 && GetGValue(topPx) > 235 && GetBValue(topPx) > 235, "top of cover was darkened");
        // Verify soft shadow darkening exists around the lower text area compared to a pure white pixel.
        const int textTop = size == S::large ? dx::dip(185, dpi) : dx::dip(60, dpi);
        const int textBottom = size == S::large ? dx::dip(213, dpi) : dx::dip(82, dpi);
        const int textLeft = size == S::large ? dx::dip(40, dpi) : dx::dip(14, dpi);
        const int textRight = box.cx - textLeft;
        int minLuma = 255;
        for (int y = textTop; y < textBottom; ++y) for (int x = textLeft; x < textRight; ++x) {
            const COLORREF px = colour(pic->pixels[y * box.cx + x]);
            const int luma = (static_cast<int>(GetRValue(px)) + static_cast<int>(GetGValue(px)) + static_cast<int>(GetBValue(px))) / 3;
            minLuma = std::min(minLuma, luma);
        }
        if (minLuma >= 220) {
            std::fprintf(stderr, "white cover minLuma=%d (expected < 220)\n", minLuma);
            require(false, "soft shadow did not darken behind text on white cover");
        }
    }
    // High-frequency vertical stripes: sharp at the top, smoothly blurred near the bottom.
    at = L"cover blur";
    auto stripedArt = std::make_shared<dx::WidgetImage>();
    stripedArt->width = 64;
    stripedArt->height = 64;
    stripedArt->pixels.resize(64 * 64);
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x)
        stripedArt->pixels[static_cast<size_t>(y) * 64 + static_cast<size_t>(x)] = (x / 4) % 2 ? 0xFFF43080u : 0xFF20D8F0u;
    const SIZE largeBox = dx::builtInWidgetSize(K::media, S::large, 144);
    const auto blurred = dx::drawWidget({K::media, 144, L::card, {}, S::large}, largeBox,
        dx::mediaContent(S::large, sampleMediaInput(stripedArt, L"Midnight City", L"M83")));
    require(blurred && *blurred, "striped cover not drawn");
    const auto rowDelta = [&](int y) {
        unsigned long long total = 0;
        for (int x = dx::dip(24, 144); x < dx::dip(70, 144); ++x) {
            const COLORREF a = colour(blurred->pixels[y * largeBox.cx + x]);
            const COLORREF b = colour(blurred->pixels[y * largeBox.cx + x + 1]);
            total += static_cast<unsigned long long>(std::abs(int(GetRValue(a)) - int(GetRValue(b))) +
                std::abs(int(GetGValue(a)) - int(GetGValue(b))) + std::abs(int(GetBValue(a)) - int(GetBValue(b))));
        }
        return total;
    };
    require(rowDelta(dx::dip(40, 144)) > rowDelta(dx::dip(270, 144)) * 3, "bottom blur did not soften artwork");
    // Verify transport glyph (pause and play) centroid sits precisely in the center of the primary pill button.
    for (const auto size : {S::compact, S::large}) for (const auto dpi : scales) for (const bool playing : {true, false}) {
        at = L"glyph center " + std::to_wstring(static_cast<int>(size)) + L"/" + std::to_wstring(dpi) +
            (playing ? L"/pause" : L"/play");
        const auto buttons = dx::mediaWidgetButtons(size, true, true);
        const auto primary = std::ranges::find_if(buttons, [](const dx::MediaWidgetButton& b) { return b.primary; });
        require(primary != buttons.end(), "primary media button missing");
        const SIZE box = dx::builtInWidgetSize(K::media, size, dpi);
        const dx::WidgetStyle style{K::media, dpi, L::card, {}, size};
        const auto what = dx::mediaContent(size, sampleMediaInput(pastelArt, L"Part of me", L"Unity", L"Spotify", playing));
        const auto pic = dx::drawWidget(style, box, what);
        require(pic && *pic, "glyph center picture not drawn");
        const COLORREF glyphInk = dx::widgetInks(style, what).of(I::onPill);
        const int x0 = dx::dip(primary->area.left, dpi), y0 = dx::dip(primary->area.top, dpi);
        const int x1 = dx::dip(primary->area.right, dpi), y1 = dx::dip(primary->area.bottom, dpi);
        double sumX = 0.0, sumY = 0.0;
        size_t hits = 0;
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
            if (colour(pic->pixels[y * box.cx + x]) == glyphInk) { sumX += x + 0.5; sumY += y + 0.5; ++hits; }
        }
        require(hits >= 10, "primary transport glyph missing");
        const double cx = (x0 + x1) * 0.5, cy = (y0 + y1) * 0.5;
        const double avgX = sumX / static_cast<double>(hits), avgY = sumY / static_cast<double>(hits);
        if (std::abs(avgX - cx) > 1.0 || std::abs(avgY - cy) > 1.0) {
            std::fprintf(stderr, "glyph offset dx=%.2f dy=%.2f (%ls)\n", avgX - cx, avgY - cy, at.c_str());
            require(false, "transport glyph is not centered inside button");
        }
    }
    // Verify left-aligned large and optional album display draw without issue.
    at = L"cover large leftAlign album";
    const SIZE largeOptBox = dx::builtInWidgetSize(K::media, S::large, 144);
    for (const bool cover : {false, true}) {
        const auto leftPic = dx::drawWidget({K::media, 144, L::card, {}, S::large}, largeOptBox,
            dx::mediaContent(S::large, sampleMediaInput(pastelArt, L"Part of me", L"Unity", L"Spotify", true, true, true, cover)));
        require(leftPic && *leftPic, "left-aligned large media with album not drawn");
    }
    // High-contrast scheme ignores photo cover and uses scheme colours only.
    const auto hc = dx::drawWidget({K::media, 192, L::card, {}, S::large, 0, dark}, dx::builtInWidgetSize(K::media, S::large, 192),
        dx::mediaContent(S::large, sampleMediaInput(stripedArt, L"Midnight City", L"M83")));
    require(hc && *hc, "high contrast cover not drawn");
    size_t own = 0;
    const SIZE hcBox = dx::builtInWidgetSize(K::media, S::large, 192);
    const size_t all = static_cast<size_t>(hcBox.cx) * static_cast<size_t>(hcBox.cy);
    for (size_t i = 0; i < all; ++i) {
        const COLORREF px = colour(hc->pixels[i]);
        for (const COLORREF known : {dark.text, dark.base, dark.fill, dark.onFill}) if (px == known) { ++own; break; }
    }
    require(own > all * 9 / 10, "high contrast cover leaked photo colours");
}

void checkNothingLeft() {
    at = L"objects";
    const auto draw = [] {
        for (const auto kind : kinds) for (const auto look : looks) {
            const auto picture = dx::drawWidget({kind, 96, look, {}, S::large, RGB(0, 120, 212)}, dx::builtInWidgetSize(kind, S::large, 96),
                content(kind, S::large));
            require(picture && *picture, "nothing was drawn");
        }
        auto coverContent = content(K::media, S::large);
        if (coverContent.media) coverContent.media->cover = true;
        const auto cover = dx::drawWidget({K::media, 96, L::card, {}, S::large}, dx::builtInWidgetSize(K::media, S::large, 96),
            coverContent);
        require(cover && *cover, "cover was not drawn");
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
        const SIZE box{px(1340), px(1010)};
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
    // Media full-bleed cover style: left column pastel sky-blue/pink reference style, right column vivid rainbow tower.
    {
        const SIZE box{px(1050), px(920)};
        const dx::ui::DibCanvas sheet(box.cx, box.cy);
        require(static_cast<bool>(sheet), "no memory for cover sheet");
        dx::ui::shadedCard(sheet.dc, {-60, -60, box.cx / 3 + 20, box.cy + 60}, 1, RGB(240, 240, 242), RGB(224, 228, 234));
        dx::ui::shadedCard(sheet.dc, {box.cx / 3 - 1, -60, box.cx * 2 / 3 + 20, box.cy + 60}, 1, RGB(50, 36, 72), RGB(18, 44, 68));
        dx::ui::shadedCard(sheet.dc, {box.cx * 2 / 3 - 1, -60, box.cx + 60, box.cy + 60}, 1, RGB(230, 88, 12), RGB(192, 52, 8));
        GdiFlush();
        const auto pastelArt = pastelCoverArtwork();
        // Synthetic white-background album art with a warm illustration shape, matching bright anime/vocaloid covers.
        auto whiteIllust = std::make_shared<dx::WidgetImage>();
        whiteIllust->width = 160;
        whiteIllust->height = 160;
        whiteIllust->pixels.assign(160 * 160, 0xFFFFFFFFu);
        for (int y = 0; y < 160; ++y) for (int x = 0; x < 160; ++x) {
            const double dx0 = (x - 84.0) / 42.0, dy0 = (y - 78.0) / 46.0;
            if (dx0 * dx0 + dy0 * dy0 < 1.0) {
                whiteIllust->pixels[static_cast<size_t>(y) * 160 + static_cast<size_t>(x)] =
                    y > 90 && std::abs(x - 80) < 28 ? 0xFFF2DDD2u : 0xFFE8C884u;
            }
            if (dx0 * dx0 + dy0 * dy0 >= 0.90 && dx0 * dx0 + dy0 * dy0 < 1.04 && y < 74)
                whiteIllust->pixels[static_cast<size_t>(y) * 160 + static_cast<size_t>(x)] = 0xFF9C989Au;
        }
        for (int col = 0; col < 3; ++col) {
            int top = 18;
            const int left = 18 + col * 350;
            for (const auto size : {S::standard, S::compact, S::wide, S::large}) {
                const SIZE has = dx::builtInWidgetSize(K::media, size, dpi);
                const bool leftAlign = col == 0 && size == S::large;
                auto shown = col == 0 ?
                    dx::mediaContent(size, sampleMediaInput(pastelArt, L"Part of me", L"Unity", L"Spotify", true, leftAlign, false, true)) :
                    col == 1 ? content(K::media, size) :
                    dx::mediaContent(size, sampleMediaInput(whiteIllust, L"散歩の邪魔 / いよわ feat. 春...", L"いよわ / iyowa", L"", true, false, false, true));
                if (shown.media) shown.media->cover = true;
                const auto picture = dx::drawWidget({K::media, dpi, L::card, {}, size}, has, shown);
                require(picture && *picture, "cover sheet widget not drawn");
                put(sheet, box, *picture, has, px(left), px(top));
                top += MulDiv(has.cy, 96, dpi) + 18;
            }
        }
        require(save(sheet, box, directory + L"\\widgets-cover.png"), "cover sheet could not be written");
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
    checkCoverStyle();
    checkNothingLeft();
    std::puts("widget pictures passed");
}
