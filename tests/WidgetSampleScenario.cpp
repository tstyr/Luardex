// The clock, monitor, weather and calendar samples: what each shows at a size and without values, dates and time
// zones, and that nothing is cut off at any size a widget can be given. The views are read and laid out by the
// code of the application, with sizes of text as generous as the faces the settings offer. No window is shown,
// but the alarm of the calendar makes its hidden one. Nothing goes to the network.
#include "../samples/plugins/calendar/alarm.h"
#include "../samples/plugins/calendar/month.h"
#include "../samples/plugins/clock/face.h"
#include "../samples/plugins/gpu-monitor/view.h"
#include "../samples/plugins/hydration/view.h"
#include "../samples/plugins/pc-status/view.h"
#include "../samples/plugins/pomodoro/view.h"
#include "../samples/plugins/system-monitor/view.h"
#include "../samples/plugins/weather/screen.h"
#include "../samples/plugins/weather/wake.h"
#include "plugins/plugin_view.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace {
void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}

// The host's sizes, written here apart from the estimates of the samples: the widths of Meiryo UI, the widest
// of the faces offered, and the line heights of Noto Sans JP, the tallest.
// plain: the font of 12, which is not bold like the others.
int wide(std::wstring_view text, int size, bool plain = false) {
    double total = 0;
    for (const wchar_t c : text)
        total += c >= 0x2000 ? 1.0 : c == L' ' || c == L':' || c == L'.' || c == L',' ? 0.35 :
            c == L'i' || c == L'l' ? 0.26 : c == L'f' || c == L't' || c == L'r' || c == L'j' ? 0.42 :
            c == L'M' || c == L'W' ? (plain ? 1.0 : 1.05) : c == L'm' ? 1.03 : c == L'%' ? 1.14 :
            c >= L'0' && c <= L'9' ? (plain ? 0.62 : 0.68) : 0.64;
    return static_cast<int>(std::ceil(total * size));
}
int fontSize(const dx::ViewNode& node) {
    if (node.type == dx::ViewType::label || node.type == dx::ViewType::badge) return 12;
    return node.type == dx::ViewType::text && node.style == dx::ViewStyle::title ? 20 : 14;
}
int lineHeight(int size) { return size == 20 ? 29 : size == 14 ? 21 : 18; }
std::wstring numberText(const dx::ViewNode& node) {
    return std::to_wstring(std::llround(node.value)) + node.text;
}
// A size in DIP in the pixels of a scale, rounded as the application rounds.
int scaled(int dip, int dpi) { return MulDiv(dip, dpi, 96); }
int naturalWidth(const dx::ViewNode& node, int dpi) {
    if (node.type == dx::ViewType::icon) return scaled(22, dpi);
    if (node.type == dx::ViewType::number) return wide(numberText(node), scaled(14, dpi));
    if (node.type == dx::ViewType::button)
        return wide(node.text, scaled(14, dpi)) + scaled(28, dpi) + (node.glyph ? scaled(24, dpi) : 0);
    if (node.type == dx::ViewType::badge) return wide(node.text, scaled(12, dpi), true) + scaled(16, dpi);
    return wide(node.text, scaled(fontSize(node), dpi), fontSize(node) == 12);
}
dx::ViewMetrics hostSizes(int dpi = 96) {
    dx::ViewMetrics sizes; // As App::viewMetrics makes them, with the tallest caption.
    sizes.dpi = dpi;
    sizes.gap = scaled(8, dpi);
    sizes.cardPadding = scaled(12, dpi);
    sizes.caption = scaled(20, dpi);
    sizes.control = scaled(34, dpi);
    sizes.slider = scaled(30, dpi);
    sizes.progress = scaled(6, dpi);
    sizes.listRow = scaled(36, dpi);
    sizes.cell = scaled(26, dpi);
    sizes.measure = [dpi](const dx::ViewNode& node, int width) {
        if (node.type == dx::ViewType::icon) return SIZE{scaled(22, dpi), scaled(22, dpi)};
        if (node.type == dx::ViewType::button) return SIZE{naturalWidth(node, dpi), scaled(34, dpi)};
        if (node.type == dx::ViewType::badge) return SIZE{std::min(naturalWidth(node, dpi), width), scaled(22, dpi)};
        const int across = naturalWidth(node, dpi), room = std::max(1, width);
        const int lines = node.type == dx::ViewType::number ? 1 : std::max(1, (across + room - 1) / room);
        return SIZE{std::min(across, width), lines * scaled(lineHeight(fontSize(node)), dpi)};
    };
    return sizes;
}
dx::ViewNode hostRead(const luardex::View& view);
int heightOf(const luardex::View& view, luardex::Size room) {
    return dx::layoutPluginView(hostRead(view), room.width, hostSizes()).height;
}
dx::ViewNode hostRead(const luardex::View& view) {
    std::wstring error;
    auto read = dx::parsePluginView(view.result(), error);
    require(read.has_value(), "the host takes the view");
    require(winrt::to_string(view.result().Stringify()).size() < luardex::wire::lineBytes - 4096,
        "the view fits in one line");
    return *read;
}
void walk(const dx::ViewNode& node, std::vector<const dx::ViewNode*>& all) {
    all.push_back(&node);
    for (const auto& child : node.children) walk(child, all);
}
std::vector<const dx::ViewNode*> partsOf(const dx::ViewNode& view, dx::ViewType type) {
    std::vector<const dx::ViewNode*> all, found;
    walk(view, all);
    for (const auto* node : all)
        if (node->type == type) found.push_back(node);
    return found;
}
size_t countOf(const dx::ViewNode& view, dx::ViewType type) { return partsOf(view, type).size(); }
std::vector<std::wstring> textsOf(const dx::ViewNode& view, dx::ViewType type) {
    std::vector<std::wstring> texts;
    for (const auto* node : partsOf(view, type)) texts.push_back(node->text);
    return texts;
}
bool viewButton(const dx::ViewNode& view, std::wstring_view id) {
    const auto* part = dx::viewPart(view, id);
    return part && part->type == dx::ViewType::button;
}
bool says(const dx::ViewNode& view, std::wstring_view words) {
    std::vector<const dx::ViewNode*> all;
    walk(view, all);
    for (const auto* node : all) {
        if (node->text.find(words) != std::wstring::npos) return true;
        for (const auto& cell : node->cells)
            if (cell.text.find(words) != std::wstring::npos) return true;
    }
    return false;
}

const std::wstring longDate = L"2026年12月25日";
const std::wstring englishDate = L"Wednesday, September 23, 2026";
const std::wstring portugueseDate = L"segunda-feira, 23 de novembro de 2026";

// Only these are meant to wrap: the sentences that give a reason, and a written out date, which the clock shows
// as it always did. Their height is counted like any other.
bool mayWrap(const std::wstring& text) {
    for (const std::wstring_view meant : {std::wstring_view(L"本体から天気の情報が届くと表示します"),
            std::wstring_view(L"本体の情報を待っています"),
            std::wstring_view(L"都市が未設定か、まだ取得できていません。設定の「天気」で都市を保存し、"
                L"「トップバーに表示」か「ウィジェットに表示」をオンにしてください"),
            std::wstring_view(L"設定の「天気」で都市を保存し、表示をオンにしてください"),
            std::wstring_view(L"設定の「天気」を確認"),
            std::wstring_view(L"天気を更新できていません。ネットワークを確認するか、設定の「天気」で「保存して更新」を押してください"),
            std::wstring_view(L"ネットワークと設定の「天気」を確認してください"), std::wstring_view(L"更新できていません"),
            std::wstring_view(L"この PC では GPU の使用量を読み取れません"), std::wstring_view(longDate),
            std::wstring_view(englishDate), std::wstring_view(portugueseDate)})
        if (text == meant) return true;
    return false;
}

luardex::Size roomOf(int width, int height) {
    const auto size = dx::widgetPartsRoom(width, height);
    return {size.width, size.height};
}

// Nothing of the view is cut off in a widget of this size, at 100, 125 and 175%. below: how far into the padding
// under the parts a view without a grid may reach. low: the parts may use all of that padding and no more; only
// rounding at the other scales may take them one pixel past the widget.
void fits(const luardex::View& view, int width, int height, const char* what, int below = 0, bool low = false) {
    const auto read = hostRead(view);
    if (countOf(read, dx::ViewType::grid)) below = 0;
    for (const int dpi : {96, 120, 168}) {
        const int across = scaled(width, dpi) - 2 * scaled(dx::widgetPadding, dpi);
        const int down = scaled(height, dpi) - 2 * scaled(dx::widgetPadding, dpi);
        const auto layout = dx::layoutPluginView(read, across, hostSizes(dpi));
        const auto fail = [&](const char* why, const std::wstring& text) {
            std::fprintf(stderr, "failed: %s at %dx%d, %d DPI: %s (%s), %d of %d high\n", what, width, height, dpi,
                why, winrt::to_string(text).c_str(), layout.height, down);
            std::exit(1);
        };
        // Rounding at the other scales may add a few pixels, which the padding takes. One line of 14 is 21 high
        // in Noto Sans JP, a unit more than the room at the smallest height: it is drawn all the same, as a
        // widget is clipped at its own edges, 14 below the room.
        const int allowed = low ? scaled(height, dpi) - scaled(dx::widgetPadding, dpi) + (dpi == 96 ? 0 : 1)
            : std::max(down + scaled(below, dpi) + (dpi == 96 ? 0 : scaled(6, dpi)),
                scaled(lineHeight(14), dpi));
        if (layout.height > allowed) fail("too tall", {});
        for (const auto& part : layout.parts) {
            const auto& node = *part.node;
            const int box = part.box.right - part.box.left;
            switch (node.type) {
            case dx::ViewType::text: case dx::ViewType::label:
                if (naturalWidth(node, dpi) > box && !mayWrap(node.text)) fail("a line that does not fit", node.text);
                break;
            case dx::ViewType::number: case dx::ViewType::button: case dx::ViewType::icon: case dx::ViewType::badge:
                if (naturalWidth(node, dpi) > box) fail("a part that does not fit", node.text);
                break;
            case dx::ViewType::grid:
                for (const auto& cell : node.cells)
                    if (wide(cell.text, scaled(14, dpi)) > box / node.columns) fail("a cell that does not fit", cell.text);
                break;
            case dx::ViewType::progress: case dx::ViewType::chart:
                if (!node.text.empty() &&
                    wide(node.text, scaled(12, dpi), true) + scaled(8, dpi) + wide(L"100%", scaled(12, dpi), true) > box)
                    fail("a caption that does not fit", node.text);
                break;
            case dx::ViewType::slider: // The label and the value beside it.
                if (wide(node.text, scaled(12, dpi), true) + scaled(8, dpi) + wide(L"000", scaled(12, dpi), true) > box)
                    fail("a caption that does not fit", node.text);
                break;
            default: break;
            }
        }
    }
}

// Calls found(at) for each at in (low, high] where what text(at) gives is not what it gave one before.
template <class Text, class Found>
void changesBetween(int low, const std::wstring& atLow, int high, const std::wstring& atHigh, const Text& text,
    const Found& found) {
    if (atLow == atHigh) return;
    if (high - low == 1) return found(high);
    const int middle = (low + high) / 2;
    const auto atMiddle = text(middle);
    changesBetween(low, atLow, middle, atMiddle, text, found);
    changesBetween(middle, atMiddle, high, atHigh, text, found);
}
template <class Text, class Found>
void changes(int low, int high, const Text& text, const Found& found) {
    auto before = text(low);
    // In spans, so that a view that comes back after another is seen.
    for (int from = low; from < high; from += 32) {
        const int to = std::min(from + 32, high);
        auto after = text(to);
        changesBetween(from, before, to, after, text, found);
        before = std::move(after);
    }
}

// The sizes a widget can be given: widths every 24 and both sides of each at which what is drawn changes, and for
// each of them the largest height and the smallest of every view, where that view is tightest. A chart that grows
// with the room is one view: its height is left out of the comparison.
template <class Draw>
void everySize(const char* what, const Draw& draw, int below = 0) {
    const auto text = [&](int width, int height) {
        std::wstring shown(draw(roomOf(width, height)).result().Stringify());
        constexpr std::wstring_view tall = L"\"height\":";
        for (size_t at; (at = shown.find(tall)) != std::wstring::npos;) {
            size_t end = at + tall.size();
            while (end < shown.size() && shown[end] >= L'0' && shown[end] <= L'9') ++end;
            shown.erase(at, end - at);
        }
        return shown;
    };
    std::set<int> widths{480};
    for (int width = 120; width < 480; width += 24) widths.insert(width);
    for (const int height : {57, 112, 200, 320})
        changes(120, 480, [&](int width) { return text(width, height); },
            [&](int width) { widths.insert({width - 1, width}); });
    for (const int width : widths) {
        const auto check = [&](int height) { fits(draw(roomOf(width, height)), width, height, what, below); };
        check(48);
        check(480);
        changes(48, 480, [&](int height) { return text(width, height); }, check);
    }
}
SYSTEMTIME moment(int year, int month, int day, int hour = 0, int minute = 0, int second = 0) {
    SYSTEMTIME time{};
    time.wYear = static_cast<WORD>(year);
    time.wMonth = static_cast<WORD>(month);
    time.wDay = static_cast<WORD>(day);
    time.wHour = static_cast<WORD>(hour);
    time.wMinute = static_cast<WORD>(minute);
    time.wSecond = static_cast<WORD>(second);
    return time;
}
unsigned long long ticks(const SYSTEMTIME& utc) {
    FILETIME file{};
    require(SystemTimeToFileTime(&utc, &file) != FALSE, "a time");
    return static_cast<unsigned long long>(file.dwHighDateTime) << 32 | file.dwLowDateTime;
}
DYNAMIC_TIME_ZONE_INFORMATION zone(std::wstring_view name) {
    static std::map<std::wstring, DYNAMIC_TIME_ZONE_INFORMATION, std::less<>> seen; // The list of Windows is long to walk.
    if (const auto at = seen.find(name); at != seen.end()) return at->second;
    const auto found = clockface::findZone(name);
    require(found.has_value(), "Windows knows the time zone");
    return seen.emplace(std::wstring(name), *found).first->second;
}

// The clock.

clockface::Face face(const clockface::Options& options, luardex::Size room, SYSTEMTIME now = moment(2026, 12, 25, 14, 5, 9),
    bool grid = true, const std::wstring& date = longDate) {
    SYSTEMTIME utc{};
    const auto tokyo = zone(L"東京");
    require(TzSpecificLocalTimeToSystemTimeEx(&tokyo, &now, &utc) != FALSE, "the moment of a time in Tokyo");
    return clockface::draw(now, utc, date, options, room, grid);
}
clockface::Options options(std::initializer_list<std::wstring_view> cities = {}) {
    clockface::Options chosen;
    for (const auto name : cities) chosen.cities.push_back({std::wstring(name), clockface::findZone(name)});
    return chosen;
}

void checkClockAsBefore() {
    // The default size with the default settings, as the clock drew itself before it knew sizes.
    const auto room = roomOf(240, 112);
    luardex::View before;
    before.row().text(L"14:05", L"title");
    before.label(longDate);
    require(face(options(), room).view.result().Stringify() == before.result().Stringify(), "the clock as it was");
    require(!face(options(), room).seconds, "the default clock wakes once a minute");

    auto halves = options();
    halves.hour24 = false;
    halves.seconds = true;
    luardex::View twelve;
    auto line = twelve.row();
    line.text(L"02:05:09", L"title");
    line.label(L"午後");
    twelve.label(longDate);
    const auto drawn = face(halves, room);
    require(drawn.view.result().Stringify() == twelve.result().Stringify() && drawn.seconds, "12 hours with seconds");

    auto plain = options();
    plain.date = false;
    require(countOf(hostRead(face(plain, room).view), dx::ViewType::label) == 0, "no date when it is turned off");
}

void checkClockSizes() {
    const auto tiny = hostRead(face(options({L"ロンドン"}), roomOf(120, 48)).view);
    require(countOf(tiny, dx::ViewType::label) == 0 && countOf(tiny, dx::ViewType::grid) == 0 &&
        says(tiny, L"14:05"), "the smallest clock is the time alone");
    require(!face(options(), roomOf(120, 48)).seconds, "and wakes once a minute");

    const auto middle = face(options(), roomOf(320, 112));
    require(countOf(hostRead(middle.view), dx::ViewType::grid) == 0 && !middle.seconds, "a middle clock has no week");

    const auto large = face(options(), roomOf(320, 320));
    const auto read = hostRead(large.view);
    // A larger widget alone must not start to wake every second: it may have been enlarged long ago.
    require(!large.seconds && says(read, L"14:05") && !says(read, L"14:05:09") && says(read, longDate),
        "a large clock that was not asked for seconds shows none");
    auto ticking = options();
    ticking.seconds = true;
    const auto counting = face(ticking, roomOf(320, 320));
    require(counting.seconds && says(hostRead(counting.view), L"14:05:09"), "and shows them when asked");
    const auto grids = partsOf(read, dx::ViewType::grid);
    require(grids.size() == 1 && grids[0]->columns == 7 && grids[0]->cells.size() == 14, "and the week");
    // Friday 2026-12-25: the week runs from Sunday the 20th.
    require(grids[0]->cells[7].text == L"20" && grids[0]->cells[12].text == L"25" &&
        grids[0]->cells[12].tone == dx::ViewTone::accent && grids[0]->cells[12].strong &&
        grids[0]->cells[13].tone == dx::ViewTone::warning && grids[0]->cells[7].tone == dx::ViewTone::danger,
        "today and the weekend are marked");

    auto quiet = options();
    quiet.detail = false;
    const auto without = face(quiet, roomOf(320, 320));
    require(!without.seconds && countOf(hostRead(without.view), dx::ViewType::grid) == 0, "which can be turned off");
    require(countOf(hostRead(face(options(), roomOf(320, 320), moment(2026, 12, 25, 14, 5, 9), false).view),
        dx::ViewType::grid) == 0, "no grid for a host without grids");

    // At the default height, two cities take the place of the date.
    const auto one = hostRead(face(options({L"ロンドン"}), roomOf(240, 112)).view);
    require(says(one, longDate) && says(one, L"ロンドン 05:05 -9時間"), "one city under the date");
    const auto two = hostRead(face(options({L"ロンドン", L"ホノルル"}), roomOf(240, 112)).view);
    require(!says(two, longDate) && says(two, L"ロンドン 05:05") && says(two, L"ホノルル 19:05 昨日"), "two cities");
}

void checkClockDates() {
    const auto weekOf = [](SYSTEMTIME now) {
        const auto read = hostRead(face(options(), roomOf(320, 320), now).view);
        std::wstring days;
        const auto grid = partsOf(read, dx::ViewType::grid).at(0);
        for (size_t index = 7; index < 14; ++index) days += grid->cells[index].text + L" ";
        return days;
    };
    require(weekOf(moment(2026, 12, 31, 23, 59, 59)) == L"27 28 29 30 31 1 2 ", "a week over the end of a year");
    require(weekOf(moment(2028, 2, 28)) == L"27 28 29 1 2 3 4 ", "a week of a leap year");
    require(weekOf(moment(2100, 2, 28)) == L"28 1 2 3 4 5 6 ", "2100 is not a leap year");

    // Too narrow for a long date: the short one is made from the moment itself.
    const auto shortDate = [](SYSTEMTIME now) {
        SYSTEMTIME utc = now;
        return hostRead(clockface::draw(now, utc, std::wstring(40, L'長'), options(), roomOf(160, 112), true).view);
    };
    require(says(shortDate(moment(2026, 12, 31, 23, 59)), L"12月31日(木)"), "the last minute of a year");
    require(says(shortDate(moment(2027, 1, 1)), L"1月1日(金)"), "the first of the next");
    require(says(shortDate(moment(2028, 2, 29)), L"2月29日(火)"), "a leap day");
}

void checkZones() {
    for (const auto& [city, key] : clockface::knownCities) {
        const auto found = clockface::findZone(city);
        require(found && key == found->TimeZoneKeyName, "every city of the list has a time zone");
    }
    require(clockface::findZone(L"Central Europe Standard Time").has_value(), "a Windows time zone ID");
    require(!clockface::findZone(L"アトランティス") && !clockface::findZone(L""), "an unknown name");

    const auto tokyo = zone(L"東京");
    const auto at = [&](std::wstring_view city, SYSTEMTIME utc) {
        SYSTEMTIME here{};
        require(SystemTimeToTzSpecificLocalTimeEx(&tokyo, &utc, &here) != FALSE, "Tokyo");
        const auto there = clockface::cityClock(utc, here, zone(city));
        require(there.has_value(), "the time of a city");
        return *there;
    };
    const auto is = [](const clockface::CityClock& clock, int day, int hour, int minute) {
        return clock.time.wDay == day && clock.time.wHour == hour && clock.time.wMinute == minute;
    };
    // Summer time of 2026 begins and ends at these moments.
    require(is(at(L"ロンドン", moment(2026, 3, 29, 0, 59)), 29, 0, 59) &&
        is(at(L"ロンドン", moment(2026, 3, 29, 1, 0)), 29, 2, 0), "London goes forward");
    require(is(at(L"ロンドン", moment(2026, 10, 25, 0, 59)), 25, 1, 59) &&
        is(at(L"ロンドン", moment(2026, 10, 25, 1, 0)), 25, 1, 0), "London goes back");
    require(at(L"ロンドン", moment(2026, 3, 29, 0, 59)).ahead == -540 &&
        at(L"ロンドン", moment(2026, 3, 29, 1, 0)).ahead == -480, "and the difference follows");
    require(is(at(L"ニューヨーク", moment(2026, 3, 8, 6, 59)), 8, 1, 59) &&
        is(at(L"ニューヨーク", moment(2026, 3, 8, 7, 0)), 8, 3, 0), "New York goes forward");
    require(is(at(L"ニューヨーク", moment(2026, 11, 1, 5, 59)), 1, 1, 59) &&
        is(at(L"ニューヨーク", moment(2026, 11, 1, 6, 0)), 1, 1, 0), "New York goes back");
    require(is(at(L"シドニー", moment(2026, 4, 4, 15, 59)), 5, 2, 59) &&
        is(at(L"シドニー", moment(2026, 4, 4, 16, 0)), 5, 2, 0), "Sydney goes back in April");
    require(is(at(L"シドニー", moment(2026, 10, 3, 15, 59)), 4, 1, 59) &&
        is(at(L"シドニー", moment(2026, 10, 3, 16, 0)), 4, 3, 0), "and forward in October");
    require(at(L"デリー", moment(2026, 6, 1)).ahead == -210, "a difference of three and a half hours");

    const auto newYear = at(L"ロンドン", moment(2026, 12, 31, 20, 0));
    require(newYear.days == -1 && newYear.time.wYear == 2026 && is(newYear, 31, 20, 0), "still last year there");
    const auto leap = at(L"ロンドン", moment(2028, 2, 28, 20, 0));
    require(leap.days == -1 && is(leap, 28, 20, 0), "a day behind across a leap day");
    require(at(L"オークランド", moment(2026, 6, 1, 14, 0)).days == 1, "already tomorrow there");


    // The line of a city keeps the name and the time longest.
    clockface::City city{L"ニューヨーク", clockface::findZone(L"ニューヨーク")};
    const auto there = at(L"ニューヨーク", moment(2026, 12, 25, 1));
    require(clockface::cityLine(city, there, true, 400) == L"ニューヨーク 20:00 昨日 -14時間", "all of it");
    require(clockface::cityLine(city, there, false, 160) == L"ニューヨーク 午後 08:00", "what fits");
    require(clockface::cityLine(city, there, true, 70).ends_with(L"… 20:00"), "a cut name");
    require(clockface::cityLine({L"どこか", {}}, {}, true, 300) == L"どこか：都市名が分かりません" &&
        clockface::cityLine({L"どこか", {}}, {}, true, 92) == L"都市名が不明", "an unknown city says so");
}

void checkClockSizesAll() {
    for (const bool hour24 : {true, false})
        for (const bool seconds : {false, true}) {
            auto chosen = options({L"サンフランシスコ", L"どこにもない町のとても長い名前"});
            chosen.hour24 = hour24;
            chosen.seconds = seconds;
            everySize("clock with cities", [&](luardex::Size room) {
                return face(chosen, room, moment(2026, 10, 28, 23, 59, 59)).view;
            });
            chosen.cities.clear();
            everySize("clock", [&](luardex::Size room) { return face(chosen, room).view; }, clockface::below);
            for (const auto* date : {&englishDate, &portugueseDate})
                everySize("clock, written out", [&](luardex::Size room) {
                    return face(chosen, room, moment(2026, 12, 25, 14, 5, 9), true, *date).view;
                }, clockface::below);
        }
}

// What the clock takes for the padding under the parts is that of the application.
static_assert(clockface::below == dx::widgetPadding);

void checkClockDateAsBefore() {
    const auto says_ = [](int width, int height, const std::wstring& date, const clockface::Options& chosen) {
        return says(hostRead(face(chosen, roomOf(width, height), moment(2026, 12, 25, 14, 5, 9), true, date).view), date);
    };
    // With no city the date stays where the padding under the parts takes it, as it did before.
    require(says_(240, 72, longDate, options()) && says_(240, 80, longDate, options()), "a low clock keeps its date");
    require(says_(240, 69, longDate, options()) && !says_(240, 68, longDate, options()) &&
        !says_(240, 64, longDate, options()), "from 69 high, where the line is whole");
    require(!says_(240, 80, longDate, options({L"ロンドン"})), "with cities the parts stay in their room");

    // A written out date of another language is shown as it was.
    luardex::View before;
    before.row().text(L"14:05", L"title");
    before.label(englishDate);
    require(face(options(), roomOf(240, 112), moment(2026, 12, 25, 14, 5, 9), true, englishDate).view.result()
        .Stringify() == before.result().Stringify(), "an English date at the declared size");
    require(says_(240, 112, portugueseDate, options()), "a date that wraps there, as it did");
    const std::wstring friday = L"Friday, December 25, 2026";
    require(says_(228, 112, friday, options()), "one line takes it below the declared width");
    require(!says_(200, 112, friday, options()) &&
        says(hostRead(face(options(), roomOf(200, 112), moment(2026, 12, 25, 14, 5, 9), true, friday).view),
            L"12月25日(金)"), "and where it does not, the short one");
}

void checkCityOffsets() {
    // Minutes ahead of UTC in December and in July, written apart from the list of the sample, so that a wrong
    // zone beside a name is caught. The dates are past ones, which a later update of Windows leaves alone.
    struct Offsets {
        const wchar_t* city;
        int december, july;
    };
    constexpr Offsets table[]{{L"東京", 540, 540}, {L"ソウル", 540, 540}, {L"北京", 480, 480}, {L"上海", 480, 480},
        {L"香港", 480, 480}, {L"台北", 480, 480}, {L"シンガポール", 480, 480}, {L"バンコク", 420, 420},
        {L"ジャカルタ", 420, 420}, {L"デリー", 330, 330}, {L"ドバイ", 240, 240}, {L"モスクワ", 180, 180},
        {L"カイロ", 120, 180}, {L"ロンドン", 0, 60}, {L"パリ", 60, 120}, {L"マドリード", 60, 120},
        {L"ベルリン", 60, 120}, {L"ローマ", 60, 120}, {L"アムステルダム", 60, 120}, {L"ニューヨーク", -300, -240},
        {L"ワシントン", -300, -240}, {L"トロント", -300, -240}, {L"シカゴ", -360, -300}, {L"デンバー", -420, -360},
        {L"ロサンゼルス", -480, -420}, {L"サンフランシスコ", -480, -420}, {L"シアトル", -480, -420},
        {L"ホノルル", -600, -600}, {L"サンパウロ", -180, -180}, {L"シドニー", 660, 600}, {L"メルボルン", 660, 600},
        {L"オークランド", 780, 720}, {L"UTC", 0, 0}};
    require(std::size(table) == clockface::knownCities.size(), "every city of the list is in this table");
    for (const auto& [city, december, july] : table) {
        const auto ahead = [&](SYSTEMTIME utc) {
            const auto there = clockface::cityClock(utc, utc, zone(city));
            require(there.has_value(), "the time of a city");
            return there->ahead;
        };
        const int inDecember = ahead(moment(2024, 12, 15, 12)), inJuly = ahead(moment(2024, 7, 15, 12));
        if (inDecember == december && inJuly == july) continue;
        std::fprintf(stderr, "failed: the offsets of %s: %d and %d, expected %d and %d\n",
            winrt::to_string(city).c_str(), inDecember, inJuly, december, july);
        std::exit(1);
    }
    require(!clockface::findZone(L"バンクーバー"), "a city whose neighbours' zone is not its own is not listed");
}

// The processor and memory.

void checkUsage() {
    usageview::Reading reading;
    reading.take(std::nullopt, 12, 32); // The first reading has no share yet.
    require(!reading.cpu && reading.processor.values.empty() && reading.memory.values.size() == 1, "no share at first");
    const auto before = hostRead(usageview::draw(reading, {232, 100}, true));
    require(says(before, L"計測中") && countOf(before, dx::ViewType::chart) == 0, "which it says, with no chart");

    reading.take(0.25, 12, 32);
    const auto once = hostRead(usageview::draw(reading, {232, 100}, true));
    require(says(once, L"25%") && countOf(once, dx::ViewType::chart) == 0, "one point is no line");
    reading.take(0.80, 12, 32);
    reading.take(0.40, 12, 32);
    reading.take(std::nullopt, 12, 32); // The first reading after a pause.
    require(reading.cpu == 0.40 && reading.processor.values == std::vector<double>({0.25, 0.80, 0.40}),
        "a figure that is kept is not measured again");
    require(reading.processor.peak() == 0.80, "the highest of the points");

    const auto middle = hostRead(usageview::draw(reading, {232, 100}, true));
    const auto charts = partsOf(middle, dx::ViewType::chart);
    require(charts.size() == 1 && charts[0]->points == reading.processor.values && says(middle, L"40%") &&
        says(middle, L"CPU・最大 80%") && says(middle, L"メモリ 12 / 32 GB"), "the declared size");
    require(heightOf(usageview::draw(reading, {232, 100}, true), {232, 100}) == 29 + 8 + 29 + 8 + 26,
        "the line takes what the figure and the memory leave");
    const auto tiny = hostRead(usageview::draw(reading, roomOf(120, 48), true));
    require(countOf(tiny, dx::ViewType::text) == 1 && says(tiny, L"CPU 40%") &&
        countOf(tiny, dx::ViewType::chart) == 0 && countOf(tiny, dx::ViewType::progress) == 0, "the smallest");
    const auto large = hostRead(usageview::draw(reading, roomOf(320, 320), true));
    require(countOf(large, dx::ViewType::chart) == 2 && says(large, L"メモリ・最大 38%"), "a large one has both lines");
    const auto old = hostRead(usageview::draw(reading, {232, 100}, false));
    require(countOf(old, dx::ViewType::chart) == 0 && countOf(old, dx::ViewType::progress) == 2, "a host without charts");

    for (int index = 0; index < 100; ++index) reading.take(index / 100.0, 12, 32);
    require(reading.processor.values.size() == 60 && reading.processor.values.front() == 0.40 &&
        reading.processor.values.back() == 0.99 && reading.memory.values.size() == 60, "the last 60 points");
    reading.take(std::numeric_limits<double>::quiet_NaN(), 40, 32);
    require(reading.processor.values.size() == 60 && reading.memory.values.back() == 1.0, "points stay in range");

    everySize("usage without figures", [](luardex::Size room) { return usageview::draw({}, room, true); });
    reading.take(1.0, 1020, 1024);
    for (const bool charts_ : {true, false})
        everySize("usage", [&](luardex::Size room) { return usageview::draw(reading, room, charts_); });
}

void checkGpu() {
    gpuview::Reading reading;
    const auto waiting = hostRead(gpuview::draw(reading, {212, 160}, true));
    require(says(waiting, L"計測中") && countOf(waiting, dx::ViewType::chart) == 0, "waiting for the first figure");

    GpuLoad load;
    load.busiest = 42;
    load.types = {{L"3D", 42}, {L"VideoDecode", 12}, {L"Copy", 3}, {L"Compute", 1}};
    reading.take(false, false, load, 512.0 * 1024 * 1024);
    reading.take(true, false, {}, 0);   // Counters that are being opened.
    reading.take(false, true, {}, 0);   // A reading that failed.
    require(reading.busiest.values == std::vector<double>({0.42}), "only what was measured is a point");
    const auto failed = hostRead(gpuview::draw(reading, {212, 160}, true));
    require(says(failed, L"読み取れません") && countOf(failed, dx::ViewType::chart) == 0, "a failure says so");
    require(says(hostRead(gpuview::draw(reading, roomOf(120, 48), true)), L"GPU 不明"), "also where it is small");

    load.busiest = 90;
    reading.take(false, false, load, 512.0 * 1024 * 1024);
    load.busiest = 42;
    reading.take(false, false, load, 512.0 * 1024 * 1024);
    const auto middle = hostRead(gpuview::draw(reading, {212, 160}, true));
    require(countOf(middle, dx::ViewType::chart) == 1 && says(middle, L"42%") && says(middle, L"GPU・最大 90%") &&
        says(middle, L"専用メモリ 512 MB") && countOf(middle, dx::ViewType::number) == 2 && says(middle, L"VideoDecode"),
        "the declared size: two kinds of engine under the line");
    const auto tall = hostRead(gpuview::draw(reading, roomOf(240, 280), true));
    require(countOf(tall, dx::ViewType::number) == 3 && !says(tall, L"Compute"), "three kinds at most");
    const auto tiny = hostRead(gpuview::draw(reading, roomOf(120, 48), true));
    require(countOf(tiny, dx::ViewType::text) == 1 && says(tiny, L"GPU 42%"), "the smallest");
    require(countOf(hostRead(gpuview::draw(reading, {212, 160}, false)), dx::ViewType::chart) == 0,
        "a host without charts");
    for (int index = 0; index < 100; ++index) reading.take(false, false, load, 0);
    require(reading.busiest.values.size() == 60, "the last 60 points");

    load.busiest = 100;
    load.types = {{std::wstring(80, L'W'), 100}, {L"High Priority Compute", 100}, {L"", 100}};
    reading.take(false, false, load, 200000.0 * 1024 * 1024);
    for (const bool charts : {true, false})
        everySize("gpu", [&](luardex::Size room) { return gpuview::draw(reading, room, charts); });
    everySize("gpu waiting", [](luardex::Size room) { return gpuview::draw({}, room, true); });
    reading.take(false, true, {}, 0);
    everySize("gpu failed", [&](luardex::Size room) { return gpuview::draw(reading, room, true); });
}

// The weather.

constexpr long long fetchedAt = 1'798'174'800; // 2026-12-25 05:00 UTC.

luardex::Weather forecast() {
    luardex::Weather weather;
    weather.available = true;
    weather.city = L"見本の市";
    weather.fetched = fetchedAt;
    weather.temperature = 12;
    weather.code = 2;
    for (int day = 25; day < 32; ++day)
        weather.days.push_back({L"2026-12-" + std::to_wstring(day), 15, 8, 3});
    for (int hour = 15; hour < 23; ++hour) weather.hours.push_back({std::to_wstring(hour) + L":00", 11, 61});
    return weather;
}

void checkWeather() {
    const long long now = fetchedAt + 60;
    const auto waiting = hostRead(weatherview::draw(std::nullopt, now, {252, 292}, true));
    require(says(waiting, L"天気を待っています") && countOf(waiting, dx::ViewType::grid) == 0, "before anything came");
    const auto none = hostRead(weatherview::draw(luardex::Weather{}, now, {252, 292}, true));
    require(says(none, L"天気がまだありません") && says(none, L"未設定") && says(none, L"設定の「天気」") &&
        countOf(none, dx::ViewType::grid) == 0, "no forecast: why and what to do");
    require(says(hostRead(weatherview::draw(luardex::Weather{}, now, roomOf(120, 48), true)), L"天気なし"),
        "also where it is small");

    const auto large = hostRead(weatherview::draw(forecast(), now, {252, 292}, true));
    require(says(large, L"12°") && says(large, L"晴れ時々くもり") && says(large, L"見本の市") && !says(large, L"古い"),
        "now");
    const auto grids = partsOf(large, dx::ViewType::grid);
    require(grids.size() == 2 && grids[0]->columns == 7 && grids[0]->cells[0].text == L"15時" &&
        grids[0]->cells[7].text == L"雨" && grids[0]->cells[14].text == L"11°", "the hours to come");
    require(grids[1]->columns == 3 && grids[1]->cells[0].text == L"25(金)" && grids[1]->cells[1].text == L"曇" &&
        grids[1]->cells[2].text == L"15°/8°" && grids[1]->cells.size() >= 9, "and the days");
    const auto middle = hostRead(weatherview::draw(forecast(), now, roomOf(280, 200), true));
    require(countOf(middle, dx::ViewType::grid) == 1 && says(middle, L"15時") && says(middle, L"最高 15° / 最低 8°"),
        "a middle one has the hours");
    const auto tiny = hostRead(weatherview::draw(forecast(), now, roomOf(120, 96), true));
    require(countOf(tiny, dx::ViewType::grid) == 0 && says(tiny, L"12°") && says(tiny, L"見本の市"), "a tiny one");
    require(says(hostRead(weatherview::draw(forecast(), now, roomOf(120, 48), true)), L"12° 晴"), "the smallest");

    require(!weatherview::isOld(forecast(), fetchedAt + 3599) && weatherview::isOld(forecast(), fetchedAt + 3600),
        "old after an hour");
    auto failed = forecast();
    failed.stale = true;
    require(weatherview::isOld(failed, now), "or when the application could not renew it");
    const auto stale = hostRead(weatherview::draw(failed, now, {252, 292}, true));
    require(says(stale, L"古い値") && says(stale, L"更新できていません") && !says(stale, L"見本の市") &&
        says(stale, L"15時"), "which it says, with what to do");
    const auto later = hostRead(weatherview::draw(forecast(), fetchedAt + 3 * 3600, {252, 292}, true));
    require(says(later, L"古い値") && !says(later, L"15時") && says(later, L"25(金)"), "hours that may be past are left out");

    // A forecast with every value missing is drawn, and says so little.
    luardex::Weather empty;
    empty.available = true;
    empty.days.push_back({});
    empty.hours.resize(8);
    const auto bare = hostRead(weatherview::draw(empty, now, {252, 292}, true));
    require(says(bare, L"−°") && countOf(bare, dx::ViewType::grid) == 1, "missing values are shown as missing");

    require(weatherview::dayLabel(L"2026-12-26") == L"26(土)" && weatherview::dayLabel(L"2028-02-29") == L"29(火)" &&
        weatherview::dayLabel(L"2027-01-01") == L"1(金)" && weatherview::dayLabel(L"2026-13-01").empty() &&
        weatherview::dayLabel(L"soon").empty(), "the days have their weekdays");
    require(weatherview::receivedText(now, now).size() == 5 && weatherview::receivedText(now - 3 * 86400, now).size() > 5 &&
        weatherview::receivedText(0, now).empty(), "when it was received");

    auto hard = forecast();
    hard.city = L"とても長い名前の市・とても長い名前の地方\n\t" + std::wstring(100, L'W');
    hard.temperature = -100;
    for (auto& day : hard.days) day.high = -100, day.low = -100;
    for (auto& hour : hard.hours) hour.temperature = -100;
    for (const long long at : {now, fetchedAt + 4 * 86400}) {
        everySize("weather", [&](luardex::Size room) { return weatherview::draw(forecast(), at, room, true); });
        everySize("weather, tall rows",
            [&](luardex::Size room) { return weatherview::draw(forecast(), at, room, true, nullptr, true); });
        everySize("weather, long", [&](luardex::Size room) { return weatherview::draw(hard, at, room, true); });
        everySize("weather, empty", [&](luardex::Size room) { return weatherview::draw(empty, at, room, true); });
    }
    everySize("weather, waiting", [&](luardex::Size room) { return weatherview::draw(std::nullopt, now, room, true); });
    everySize("weather, none", [&](luardex::Size room) { return weatherview::draw(luardex::Weather{}, now, room, true); });
}

// Seconds since 1970 of a time on the clock of this PC.
long long localSeconds(int year, int month, int day, int hour, int minute = 0) {
    const auto local = moment(year, month, day, hour, minute);
    SYSTEMTIME utc{};
    require(TzSpecificLocalTimeToSystemTime(nullptr, &local, &utc) != FALSE, "a time of this PC");
    return static_cast<long long>(ticks(utc) / 10'000'000ull) - 11644473600LL;
}

void checkWeatherDays() {
    const long long noon = localSeconds(2026, 12, 24, 12), midnight = noon + 12 * 3600;
    auto weather = forecast();
    weather.fetched = noon;
    weather.days.clear();
    for (int day = 24; day < 31; ++day) weather.days.push_back({L"2026-12-" + std::to_wstring(day), day - 10, 1, 3});
    weather.updated = L"2026-12-24 12:00"; // A city whose clock is that of this PC.

    require(weatherview::nextWake(weather, noon + 60) == noon + 3600, "wakes when the forecast turns old");
    require(weatherview::nextWake(weather, noon + 3600) == noon + 3 * 3600, "then when its hours may be past");
    require(weatherview::nextWake(weather, noon + 3 * 3600) == midnight, "then when the day ends");
    require(weatherview::nextWake(weather, midnight) == midnight + 86400, "and at the end of the next");
    auto failed = weather;
    failed.stale = true;
    require(weatherview::nextWake(failed, noon + 60) == noon + 3 * 3600, "old already");
    require(!weatherview::nextWake(luardex::Weather{}, noon), "nothing to wait for without a forecast");


    const auto same = hostRead(weatherview::draw(weather, noon + 3600, {252, 292}, true));
    require(says(same, L"古い値（12:00 取得）") && says(same, L"24(木)"), "old on the same day");
    const auto after = hostRead(weatherview::draw(weather, midnight + 60, {252, 292}, true));
    require(says(after, L"古い値（12/24 12:00 取得）") && !says(after, L"24(木)") && says(after, L"25(金)"),
        "after midnight the values are of yesterday, and its day is over");
    const auto middle = hostRead(weatherview::draw(weather, midnight + 60, roomOf(280, 200), true));
    require(says(middle, L"最高 15° / 最低 1°"), "today's highest is not yesterday's");
    require(says(hostRead(weatherview::draw(weather, midnight + 60, roomOf(150, 112), true)), L"12/24 の値"),
        "a narrow one names the day too");
    require(says(hostRead(weatherview::draw(weather, midnight + 60, roomOf(240, 64), true)), L"12/24 の値") &&
        says(hostRead(weatherview::draw(weather, noon + 3600, roomOf(240, 64), true)), L"古い値"),
        "also where there is no line below");
}

// Seconds since 1970 of a time in UTC.
long long utcSeconds(int year, int month, int day, int hour, int minute = 0) {
    return static_cast<long long>(ticks(moment(year, month, day, hour, minute)) / 10'000'000ull) - 11644473600LL;
}

// A city that is hours away from the PC. The PC has the zone that is given, so that this holds wherever it runs.
void checkWeatherAbroad() {
    const auto tokyo = zone(L"東京"), newYork = zone(L"ニューヨーク");
    // Received at 13:00 UTC on Thursday 24 December: 08:00 in New York, 22:00 in Tokyo.
    const long long fetched = utcSeconds(2026, 12, 24, 13);
    const auto of = [&](const wchar_t* updated) {
        auto weather = forecast();
        weather.fetched = fetched;
        weather.updated = updated; // The reading at the city, 14 minutes old.
        weather.days.clear();
        for (int day = 24; day < 31; ++day)
            weather.days.push_back({L"2026-12-" + std::to_wstring(day), day - 10, 1, 3});
        return weather;
    };
    const auto shown = [](const luardex::Weather& weather, long long now, const DYNAMIC_TIME_ZONE_INFORMATION& pc,
        luardex::Size room = {252, 292}) { return hostRead(weatherview::draw(weather, now, room, true, &pc)); };
    const auto low = roomOf(240, 64); // No line below the temperature.

    // A PC in Tokyo showing New York.
    const auto west = of(L"2026-12-24 07:46");
    const long long here = utcSeconds(2026, 12, 24, 15), there = utcSeconds(2026, 12, 25, 5);
    require(weatherview::nextWake(west, fetched + 3600, &tokyo) == here, "wakes when the date of this PC changes");
    require(says(shown(west, here + 1800, tokyo), L"古い値（12/24 22:00 取得）") &&
        says(shown(west, here + 1800, tokyo), L"24(木)"), "for the time it shows, while the city keeps its day");
    require(says(shown(west, here + 1800, tokyo, low), L"古い値") &&
        !says(shown(west, here + 1800, tokyo, low), L"の値"), "and the values are not called yesterday's");
    require(weatherview::nextWake(west, utcSeconds(2026, 12, 24, 16), &tokyo) == there, "wakes at midnight there");
    require(says(shown(west, there - 1, tokyo), L"24(木)"), "until then it is the 24th there");
    require(!says(shown(west, there, tokyo), L"24(木)") && says(shown(west, there, tokyo), L"25(金)"),
        "from then that day is over");
    require(says(shown(west, there, tokyo, roomOf(280, 200)), L"最高 15° / 最低 1°") &&
        says(shown(west, there, tokyo, low), L"12/24 の値"), "and what is left of it is named by it");

    // A PC in New York showing Tokyo.
    const auto east = of(L"2026-12-24 21:46");
    const long long ahead = utcSeconds(2026, 12, 24, 15);
    require(weatherview::nextWake(east, fetched + 3600, &newYork) == ahead, "wakes at midnight in Tokyo");
    require(!says(shown(east, ahead, newYork), L"24(木)") && says(shown(east, ahead, newYork), L"25(金)") &&
        says(shown(east, ahead, newYork), L"古い値（08:00 取得）"), "while this PC is still in the morning");
    require(says(shown(east, ahead, newYork, low), L"12/24 の値"), "also where there is no line below");

    auto untold = west;
    untold.updated.clear();
    require(says(shown(untold, there + 86400, tokyo), L"24(木)"), "no day is left out where the city's date is not told");

    // Summer time begins in New York on 8 March 2026 and ends on 1 November: days of 23 and 25 hours.
    require(weatherview::nextPcDay(utcSeconds(2026, 3, 8, 5, 30), &newYork) == utcSeconds(2026, 3, 9, 4), "23 hours");
    require(weatherview::nextPcDay(utcSeconds(2026, 3, 8, 8), &newYork) == utcSeconds(2026, 3, 9, 4), "after the change");
    require(weatherview::nextPcDay(utcSeconds(2026, 11, 1, 4, 30), &newYork) == utcSeconds(2026, 11, 2, 5), "25 hours");
}

// The timer the weather wakes by.
void checkWeatherWake() {
    std::atomic<int> woken{};
    weatherview::Wake wake([&] { ++woken; });
    const auto now = [] {
        return static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());
    };
    const auto reached = [&](int count) {
        for (int tries = 0; tries < 100 && woken < count; ++tries) Sleep(50);
        return woken == count;
    };
    wake.at(now() - 10);
    require(reached(1), "a moment that has passed wakes at once");
    wake.at(now() + 3600);
    wake.at(now() + 1);
    require(reached(2), "a new moment takes the place of the old one");
    wake.at(now() + 1);
    wake.off();
    Sleep(2500);
    require(woken == 2, "nothing wakes after off()");
}

// The calendar.

using monthview::Date;
using monthview::YearMonth;

void checkMonths() {
    require(monthview::leapYear(2000) && monthview::leapYear(2028) && !monthview::leapYear(2100) &&
        !monthview::leapYear(2026), "leap years");
    require(monthview::daysIn({2028, 2}) == 29 && monthview::daysIn({2100, 2}) == 28 &&
        monthview::daysIn({2026, 12}) == 31, "days in a month");
    require(monthview::addMonths({2026, 12}, 1) == YearMonth{2027, 1} &&
        monthview::addMonths({2027, 1}, -1) == YearMonth{2026, 12}, "over the end of a year");
    // Every day from 1999 to 2101 follows the one before, and its weekday too.
    for (long long day = monthview::dayNumber({1999, 1, 1}); day < monthview::dayNumber({2101, 1, 1}); ++day) {
        const Date date = monthview::dateOf(day), next = monthview::dateOf(day + 1);
        require(monthview::dayNumber(date) == day && (next.day == date.day + 1 ||
            (next.day == 1 && date.day == monthview::daysIn({date.year, date.month}))), "the days follow each other");
    }
    require(monthview::weekday(monthview::dayNumber({2026, 12, 25})) == 5 &&
        monthview::weekday(monthview::dayNumber({1969, 12, 28})) == 0, "weekdays");

    const auto blanks = [](YearMonth month, bool monday) {
        const auto cells = monthview::monthCells(month, monday);
        return static_cast<int>(std::count(cells.begin(), cells.end(), 0));
    };
    require(blanks({2026, 2}, false) == 0 && blanks({2026, 2}, true) == 6 && blanks({2026, 12}, false) == 2 &&
        blanks({2026, 12}, true) == 1 && blanks({2026, 8}, false) == 6, "where a month begins");
    require(monthview::monthCells({2028, 2}, false).back() == 29, "a leap day");
}

luardex::View calendarView(Date today, std::optional<YearMonth> viewed, bool mondayFirst, luardex::Size room,
    bool grid) {
    return monthview::draw(today, viewed, mondayFirst, room, grid);
}

void checkMonthReached() {
    std::optional<YearMonth> viewed{YearMonth{2027, 1}};
    monthview::draw({2026, 12, 31}, viewed, false, {292, 252}, true);
    require(viewed == YearMonth{2027, 1}, "a month turned to stays");
    monthview::draw({2027, 1, 1}, viewed, false, {292, 252}, true);
    require(!viewed, "until the days reach it");
    require(says(hostRead(monthview::draw({2027, 2, 1}, viewed, false, {292, 252}, true)), L"2027年2月"),
        "from where it follows today again");
}

void checkCalendar() {
    const Date today{2026, 12, 25};
    const auto cellsOf = [](const dx::ViewNode& view) { return partsOf(view, dx::ViewType::grid).at(0)->cells; };
    const auto marked = [](const std::vector<dx::ViewCell>& cells) {
        std::wstring found;
        for (const auto& cell : cells)
            if (cell.tone == dx::ViewTone::accent) found += cell.text;
        return found;
    };

    const auto large = hostRead(calendarView(today, {}, false, {292, 252}, true));
    require(says(large, L"2026年12月") && textsOf(large, dx::ViewType::button) == std::vector<std::wstring>({L"前月", L"翌月"}),
        "the month with the buttons to turn it");
    const auto cells = cellsOf(large);
    require(cells.size() == 7 + 2 + 31 && cells[0].text == L"日" && cells[0].tone == dx::ViewTone::danger &&
        cells[6].text == L"土" && cells[6].tone == dx::ViewTone::warning && marked(cells) == L"25", "today is marked");
    require(cells[13].text == L"5" && cells[13].tone == dx::ViewTone::warning && cells[14].text == L"6" &&
        cells[14].tone == dx::ViewTone::danger, "the weekend has its colours");
    const auto monday = cellsOf(hostRead(calendarView(today, {}, true, {292, 252}, true)));
    require(monday[0].text == L"月" && monday[6].text == L"日" && monday[6].tone == dx::ViewTone::danger &&
        monday[8].text == L"1", "weeks can begin on Monday");

    std::optional<YearMonth> viewed;
    require(monthview::turn(L"next", viewed, today) && viewed == YearMonth{2027, 1}, "to the next month");
    const auto next = hostRead(calendarView(today, viewed, false, {292, 252}, true));
    require(says(next, L"2027年1月") && marked(cellsOf(next)).empty() &&
        textsOf(next, dx::ViewType::button) == std::vector<std::wstring>({L"前月", L"今月", L"翌月"}),
        "with a way back, and no mark");
    require(monthview::turn(L"prev", viewed, today) && !viewed, "a month turned back to follows today again");
    require(monthview::turn(L"prev", viewed, today) && viewed == YearMonth{2026, 11} &&
        monthview::turn(L"today", viewed, today) && !viewed && !monthview::turn(L"today", viewed, today) &&
        !monthview::turn(L"other", viewed, today), "the buttons");
    viewed = YearMonth{9999, 12};
    require(!monthview::turn(L"next", viewed, today), "no month past what a date holds");

    // The next day is the one the view is drawn with.
    const auto newYear = hostRead(calendarView({2027, 1, 1}, {}, false, {292, 252}, true));
    require(says(newYear, L"2027年1月") && marked(cellsOf(newYear)) == L"1", "a new year");
    require(marked(cellsOf(hostRead(calendarView({2028, 2, 29}, {}, false, {292, 252}, true)))) == L"29", "leap day");

    // The heights the host gives the parts: the buttons, the gap and the rows of the grid.
    require(heightOf(calendarView(today, {}, false, {292, 252}, true), {292, 252}) == 34 + 8 + 6 * 26, "five weeks");
    require(heightOf(calendarView({2026, 8, 1}, {}, false, {292, 252}, true), {292, 252}) == 34 + 8 + 7 * 26,
        "six weeks fill the declared size");

    // Sizes: the month, the week, the day.
    const auto other = std::optional<YearMonth>{YearMonth{2027, 3}};
    const auto middle = hostRead(calendarView(today, other, false, roomOf(280, 240), true));
    require(countOf(middle, dx::ViewType::button) == 0 && says(middle, L"2026年12月") && cellsOf(middle).size() > 14,
        "a middle one shows this month, without buttons");
    const auto week = hostRead(calendarView(today, {}, false, roomOf(240, 112), true));
    require(cellsOf(week).size() == 14 && marked(cellsOf(week)) == L"25" && cellsOf(week)[7].text == L"20" &&
        says(week, L"12月25日(金)"), "a low one shows the week");
    const auto turned = cellsOf(hostRead(calendarView({2027, 1, 1}, {}, true, roomOf(240, 112), true)));
    require(turned[7].text == L"28" && marked(turned) == L"1", "a week over the end of a year");
    const auto tiny = hostRead(calendarView(today, {}, false, roomOf(160, 96), true));
    require(countOf(tiny, dx::ViewType::grid) == 0 && says(tiny, L"12月25日") && says(tiny, L"金曜日"), "today alone");
    require(says(hostRead(calendarView(today, {}, false, roomOf(120, 48), true)), L"12/25(金)"), "the smallest");

    for (const Date date : {today, Date{2026, 8, 31}}) // Months of five and of six weeks.
        for (const bool monday_ : {false, true})
            for (const auto& month : {std::optional<YearMonth>{}, std::optional<YearMonth>{YearMonth{2026, 8}}}) {
                everySize("calendar", [&](luardex::Size room) { return calendarView(date, month, monday_, room, true); });
                everySize("calendar, tall rows", [&](luardex::Size room) {
                    auto viewed = month;
                    return monthview::draw(date, viewed, monday_, room, true, true);
                });
            }
    everySize("calendar without grids", [&](luardex::Size room) { return calendarView(today, {}, false, room, false); });
}


// What a view tells, as facts rather than strings: a shorter form of the same thing is the same fact. A widget
// that is given more room must not tell less.
using Facts = std::set<std::wstring>;

bool has(const std::wstring& text, std::wstring_view words) { return text.find(words) != std::wstring::npos; }
// A digit followed by these words, as in a month or a day.
bool counted(const std::wstring& text, wchar_t word) {
    for (size_t at = 1; at < text.size(); ++at)
        if (text[at] == word && iswdigit(text[at - 1])) return true;
    return false;
}
std::vector<const dx::ViewNode*> allOf(const dx::ViewNode& view) {
    std::vector<const dx::ViewNode*> all;
    walk(view, all);
    return all;
}

Facts clockFacts(const dx::ViewNode& view, const clockface::Options& chosen) {
    Facts facts;
    bool main = true;
    for (const auto* node : allOf(view)) {
        if (node->type == dx::ViewType::grid) facts.insert(L"week");
        if (node->type == dx::ViewType::text && main) {
            main = false;
            facts.insert(L"time");
            if (std::count(node->text.begin(), node->text.end(), L':') == 2) facts.insert(L"seconds");
            continue;
        }
        if (node->type != dx::ViewType::label) continue;
        const std::wstring& text = node->text;
        if (text == L"午前" || text == L"午後") facts.insert(L"half of the day");
        else if ((counted(text, L'月') && counted(text, L'日')) || text == englishDate || text == portugueseDate)
            facts.insert(L"date");
        else {
            for (const auto& city : chosen.cities)
                if (text.starts_with(city.name.substr(0, 2)) || (!city.zone && has(text, L"都市名が")))
                    facts.insert(L"city " + city.name);
        }
    }
    return facts;
}
Facts calendarFacts(const dx::ViewNode& view) {
    Facts facts;
    for (const auto* node : allOf(view)) {
        const std::wstring& text = node->text;
        if (node->type == dx::ViewType::button) facts.insert(L"button " + node->id);
        if (node->type == dx::ViewType::grid) {
            facts.insert(L"weekday");
            if (node->cells.size() >= 14) facts.insert(L"the week");
            if (node->cells.size() >= 35) facts.insert(L"the month's days");
            for (const auto& cell : node->cells)
                if (cell.tone == dx::ViewTone::accent) facts.insert(L"today");
        }
        if (node->type != dx::ViewType::text && node->type != dx::ViewType::label) continue;
        if (counted(text, L'月') || has(text, L"/")) facts.insert(L"month");
        if (counted(text, L'日') || has(text, L"/")) facts.insert(L"today");
        if (has(text, L"曜日") || has(text, L"(")) facts.insert(L"weekday");
    }
    return facts;
}
Facts usageFacts(const dx::ViewNode& view) {
    Facts facts;
    for (const auto* node : allOf(view)) {
        const std::wstring& text = node->text;
        const bool words = node->type == dx::ViewType::text || node->type == dx::ViewType::label;
        if (node->type == dx::ViewType::icon || (words && has(text, L"CPU"))) facts.insert(L"what it is");
        if (node->type == dx::ViewType::text && (has(text, L"%") || has(text, L"計測中"))) facts.insert(L"figure");
        if (node->type == dx::ViewType::label && has(text, L"最大")) facts.insert(L"peak");
        if (node->type == dx::ViewType::chart)
            facts.insert(has(text, L"メモリ") ? L"memory line" : L"CPU line");
        if (node->type == dx::ViewType::progress && has(text, L"メモリ")) {
            facts.insert(L"memory");
            if (has(text, L"GB")) facts.insert(L"memory amount");
        }
    }
    return facts;
}
Facts gpuFacts(const dx::ViewNode& view) {
    Facts facts;
    int engines = 0;
    for (const auto* node : allOf(view)) {
        const std::wstring& text = node->text;
        const bool words = node->type == dx::ViewType::text || node->type == dx::ViewType::label;
        if (node->type == dx::ViewType::icon || (words && has(text, L"GPU"))) facts.insert(L"what it is");
        if (node->type == dx::ViewType::text && (has(text, L"%") || has(text, L"計測中") || has(text, L"不明")))
            facts.insert(L"figure");
        if (words && has(text, L"読み取れません")) {
            facts.insert(L"why");
            facts.insert(L"figure");
        }
        if (node->type == dx::ViewType::label && has(text, L"最大")) facts.insert(L"peak");
        if (node->type == dx::ViewType::label && has(text, L"MB")) facts.insert(L"dedicated memory");
        if (node->type == dx::ViewType::chart) facts.insert(L"line");
        if (node->type == dx::ViewType::number) facts.insert(L"engine " + std::to_wstring(engines++));
    }
    return facts;
}
Facts pomodoroFacts(const dx::ViewNode& view) {
    Facts facts;
    for (const auto* node : allOf(view)) {
        const std::wstring& text = node->text;
        if (node->type == dx::ViewType::button) facts.insert(L"button " + node->id);
        if (node->type == dx::ViewType::progress) facts.insert(L"progress");
        if (node->type == dx::ViewType::badge) facts.insert(L"state");
        if (node->type == dx::ViewType::text && has(text, L":")) facts.insert(L"time");
        if (node->type == dx::ViewType::label && has(text, L"回")) facts.insert(L"finished");
        else if (node->type == dx::ViewType::text && (has(text, L"作業") || has(text, L"休憩"))) facts.insert(L"phase");
    }
    return facts;
}
Facts waterFacts(const dx::ViewNode& view) {
    Facts facts;
    for (const auto* node : allOf(view)) {
        const std::wstring& text = node->text;
        if (node->type == dx::ViewType::button || node->type == dx::ViewType::slider)
            facts.insert(L"control " + node->id);
        if (node->type == dx::ViewType::badge) facts.insert(L"reached");
        if (node->type == dx::ViewType::icon || text == L"水分補給") facts.insert(L"title");
        if ((node->type == dx::ViewType::progress || node->type == dx::ViewType::text) && has(text, L"/"))
            facts.insert(L"count");
    }
    return facts;
}
Facts statusFacts(const dx::ViewNode& view) {
    Facts facts;
    int bars = 0;
    for (const auto* node : allOf(view)) {
        const std::wstring& text = node->text;
        if (node->type == dx::ViewType::progress) facts.insert(L"bar " + std::to_wstring(bars++));
        // As a badge, or in the lowest widgets as a label: the same warning either way.
        if (has(text, L"残")) facts.insert(L"warning");
        const bool words = node->type == dx::ViewType::text || node->type == dx::ViewType::label ||
            node->type == dx::ViewType::badge;
        if (!words) continue;
        if (!has(text, L"残") && text.size() > 2 && text[1] == L':') {
            facts.insert(L"drive " + text.substr(0, 1));
            if (has(text, L" / ")) facts.insert(L"size " + text.substr(0, 1));
        }
        if (has(text, L"ほか")) facts.insert(L"other drives");
        if (has(text, L"ディスク")) facts.insert(L"drives state");
        if (has(text, L"電源") || has(text, L"電池") || has(text, L"バッテリー")) facts.insert(L"power");
        if (has(text, L"ネット") || has(text, L"接続済") || has(text, L"未接続") || has(text, L"制限") ||
            has(text, L"従量") || has(text, L"通信"))
            facts.insert(L"network");
    }
    return facts;
}

// Every size a widget snaps to: 16 DIP apart.
std::vector<int> snapped(int low, int high) {
    std::vector<int> sizes;
    for (int size = low; size < high; size += 16) sizes.push_back(size);
    sizes.push_back(high);
    return sizes;
}
int losses = 0;
// What a size may leave out although a smaller one showed it: the two places where a sample keeps the older
// arrangement, which the newer part of the check does not ask it to change.
using Allowed = bool (*)(const std::wstring& fact, int height);
bool nothingAllowed(const std::wstring&, int) { return false; }
// Where the days of the week only just fit, they stand without the month's name.
bool unnamedWeek(const std::wstring& fact, int height) {
    const int room = height - 28;
    return fact == L"month" && room >= 2 * 26 && room < 2 * 26 + 18 + 8;
}
// A month of six weeks has the same place just above the height at which its days fit.
bool unnamedSixWeeks(const std::wstring& fact, int height) {
    const int room = height - 28;
    return unnamedWeek(fact, height) || (fact == L"month" && room >= 7 * 26 && room < 7 * 26 + 18 + 8);
}
// Where the line of the memory appears, it takes the place of the chart of the processor.
bool memoryFirst(const std::wstring& fact, int height) {
    const int room = height - 28;
    return fact == L"CPU line" && room >= 29 + 8 + 26 && room < 29 + 8 + 26 + 8 + 24;
}

// No size tells less than the next smaller one, in width or in height, at every size a widget snaps to. With
// exact, the heights in between at which the view changes are compared too: sizes set without snapping.
template <class Draw, class FactsOf>
void nothingLost(const std::string& what, const Draw& draw, const FactsOf& factsOf, bool exact = false,
    Allowed allowed = nothingAllowed) {
    const auto widths = snapped(120, 480), heights = snapped(48, 480);
    std::vector<Facts> below(widths.size());
    int found = 0;
    const auto at = [&](int width, int height) { return factsOf(hostRead(draw(roomOf(width, height)))); };
    const auto keeps = [&](const Facts& facts, const Facts& smaller, int width, int height, const char* from) {
        for (const auto& fact : smaller) {
            if (facts.contains(fact) || allowed(fact, height)) continue;
            if (!found++)
                std::fprintf(stderr, "lost: %s: \"%s\" at %dx%d, shown when %s\n", what.c_str(),
                    winrt::to_string(fact).c_str(), width, height, from);
        }
    };
    for (const int height : heights) {
        Facts left;
        for (size_t index = 0; index < widths.size(); ++index) {
            const auto facts = at(widths[index], height);
            keeps(facts, left, widths[index], height, "narrower");
            keeps(facts, below[index], widths[index], height, "lower");
            left = facts;
            below[index] = facts;
        }
    }
    if (exact)
        for (const int width : widths)
            changes(48, 480, [&](int height) {
                return std::wstring(draw(roomOf(width, height)).result().Stringify());
            }, [&](int height) { keeps(at(width, height), at(width, height - 1), width, height, "a unit lower"); });
    if (found) std::fprintf(stderr, "  %d facts lost in all\n", found);
    losses += found;
}
// Nothing is cut off at any size, for the views that leave out parts. A button of 34 does not fit in the room of
// the lowest widgets: it reaches into the padding below. At 125 and 175% rounding takes it one pixel past the
// widget, which clips that pixel of the button; its words are whole.
template <class Draw>
void fitsEverywhere(const char* what, const Draw& draw) {
    for (const int height : snapped(48, 480))
        for (const int width : snapped(120, 480)) {
            const auto room = roomOf(width, height);
            fits(draw(room), width, height, what, 0, room.height < 34);
        }
    // And at both sides of every height at which the view changes, for the narrowest widgets and the usual ones.
    for (const int width : {120, 168, 200, 280, 480})
        changes(48, 480, [&](int height) {
            return std::wstring(draw(roomOf(width, height)).result().Stringify());
        }, [&](int height) {
            for (const int side : {height - 1, height}) {
                const auto room = roomOf(width, side);
                fits(draw(room), width, side, what, 0, room.height < 34);
            }
        });
}

// The Pomodoro, water and PC status samples.

pomoview::Shown pomodoro(bool resting, bool running, int finished = 0) {
    return {resting, running, resting ? 299 : 24 * 60 + 59, resting ? 300 : 25 * 60, finished};
}
DriveSummary drivesOf(int count, bool full) {
    std::vector<Drive> drives;
    constexpr unsigned long long gigabyte = 1024ull * 1024 * 1024;
    for (int index = 0; index < count; ++index)
        drives.push_back({static_cast<wchar_t>(L'C' + index), 930 * gigabyte,
            (full && index == 1 ? 40 : 512 - index) * gigabyte});
    return summarize(drives, L'C');
}
const Power mains{L"ac", 100}, flat{L"battery", 12}, asking{};
const Network online{L"internet", true}, offline{L"none", false};

void checkNewSizesAsBefore() {
    luardex::View timer;
    auto head = timer.row();
    head.text(L"作業", L"strong").spacer().badge(L"停止中", L"neutral");
    timer.text(L"24:59", L"title");
    timer.progress(1.0 / 1500);
    timer.row().button(L"toggle", L"開始").button(L"reset", L"最初から").button(L"skip", L"次へ");
    timer.label(L"終えた作業 3 回");
    for (const luardex::Size room : {luardex::Size{252, 156}, luardex::Size{332, 100000}})
        require(pomoview::draw(pomodoro(false, false, 3), room).result().Stringify() == timer.result().Stringify(),
            "the Pomodoro at its declared size, and in its panel, as it was");

    luardex::View water;
    water.row().icon(L'\uEB42', {}, L"水").text(L"水分補給", L"strong").spacer();
    water.progress(3.0 / 8, L"3 / 8 杯");
    water.row().button(L"minus", L"戻す").button(L"plus", L"1 杯飲んだ");
    water.slider(L"goal", L"目標（杯）", 8, 4, 16, 1);
    require(waterview::draw(3, 8, {232, 168}).result().Stringify() == water.result().Stringify(),
        "the water widget at its declared size as it was");

    const std::optional<DriveSummary> drives = drivesOf(2, false);
    luardex::View status;
    auto disk = status.row();
    disk.icon(L'\uEDA2').text(L"ディスク", L"strong").spacer();
    for (const auto& row : drives->rows) {
        status.label(row.text);
        status.progress(row.used);
    }
    status.row().icon(L'\uE945').text(L"電源", L"strong").spacer().label(L"電源に接続・100%");
    status.row().icon(L'\uE774').text(L"ネットワーク", L"strong").spacer().label(L"接続済み・従量制");
    require(statusview::draw(drives, mains, online, {272, 180}).result().Stringify() == status.result().Stringify(),
        "the PC status at its declared size as it was");
}

// The kind and the size of text of every part, and what the buttons say: what a new figure must not change.
std::wstring shapeOf(const dx::ViewNode& view) {
    std::wstring shape;
    for (const auto* node : allOf(view)) {
        shape += std::to_wstring(static_cast<int>(node->type)) + L"." + std::to_wstring(static_cast<int>(node->style));
        if (node->type == dx::ViewType::button) shape += node->text;
        shape += L" ";
    }
    return shape;
}

// A widget without the icon keeps its parts and the size of its figure whatever the figure is, and the water
// widget keeps its buttons from the ninth glass to the tenth.
void checkShapesKept() {
    for (int width = 120; width < 228; ++width) {
        const auto room = roomOf(width, 128);
        std::set<std::wstring> usage, gpu;
        for (const int share : {5, 40, 100}) {
            usageview::Reading processor;
            processor.take(1.0, 12, 32);
            processor.take(share / 100.0, 12, 32);
            usage.insert(shapeOf(hostRead(usageview::draw(processor, room, true))));
            gpuview::Reading graphics;
            GpuLoad load;
            load.busiest = 100;
            graphics.take(false, false, load, 0);
            load.busiest = share;
            graphics.take(false, false, load, 0);
            gpu.insert(shapeOf(hostRead(gpuview::draw(graphics, room, true))));
        }
        require(usage.size() == 1, "one shape of the usage widget whatever the value");
        require(gpu.size() == 1, "one shape of the GPU widget whatever the value");
    }
    for (int width = 120; width <= 480; ++width)
        for (const int height : {64, 112, 196}) {
            const auto room = roomOf(width, height);
            require(shapeOf(hostRead(waterview::draw(9, 16, room))) == shapeOf(hostRead(waterview::draw(10, 16, room))),
                "the tenth glass takes no button away");
        }
}

// What Issue 445 found.
void checkSizesFixed() {
    // The clock at its declared size with two cities keeps the date, beside the time.
    const auto two = hostRead(face(options({L"ロンドン", L"ホノルル"}), roomOf(240, 112)).view);
    require(says(two, L"12月25日(金)") && says(two, L"ロンドン") && says(two, L"ホノルル"), "a date beside two cities");

    // A month of five weeks names itself at 260x230.
    const Date today{2026, 12, 25};
    require(says(hostRead(calendarView(today, {}, false, roomOf(260, 230), true)), L"2026年12月"), "a month's name");

    // A large usage widget gives the room to its lines, and none of them beyond what every host draws.
    usageview::Reading usage;
    for (int index = 0; index < 8; ++index) usage.take(0.4, 12, 32);
    const auto large = usageview::draw(usage, roomOf(480, 480), true);
    const auto filled = hostRead(large);
    const auto charts = partsOf(filled, dx::ViewType::chart);
    require(charts.size() == 2 && charts[0]->value == 160 && charts[1]->value > 48 && charts[1]->value <= 160 &&
        heightOf(large, roomOf(480, 480)) > roomOf(480, 480).height - 48, "the usage lines fill a large widget");

    // A large GPU widget shows more kinds of engine, each with its figure at the right end of its line.
    gpuview::Reading gpu;
    GpuLoad load;
    load.busiest = 42;
    for (const auto name : {L"3D", L"VideoDecode", L"Copy", L"Compute", L"VideoEncode", L"Security", L"Legacy"})
        load.types.push_back({name, 42.0 - load.types.size()});
    for (int index = 0; index < 8; ++index) gpu.take(false, false, load, 512.0 * 1024 * 1024);
    const auto view = hostRead(gpuview::draw(gpu, roomOf(480, 480), true));
    require(countOf(view, dx::ViewType::number) > 3, "more engines where the line is already at its tallest");
    const auto room = roomOf(480, 480);
    for (const auto& part : dx::layoutPluginView(view, room.width, hostSizes()).parts)
        if (part.node->type == dx::ViewType::number)
            require(part.box.right == room.width, "the figure of an engine at the right");

    // A low Pomodoro, water or status widget leaves out what it cannot hold, and keeps what is used.
    const auto pomo = pomoview::draw(pomodoro(false, true), roomOf(200, 112));
    require(countOf(hostRead(pomo), dx::ViewType::button) >= 1 &&
        heightOf(pomo, roomOf(200, 112)) <= roomOf(200, 112).height, "the timer's button in a low widget");
    const auto water = waterview::draw(3, 8, roomOf(200, 112));
    require(viewButton(hostRead(water), L"plus") && heightOf(water, roomOf(200, 112)) <= roomOf(200, 112).height,
        "the water button in a low widget");
    const auto status = statusview::draw(drivesOf(2, false), mains, online, roomOf(300, 128));
    require(heightOf(status, roomOf(300, 128)) <= roomOf(300, 128).height, "the status in a low widget");
}

void checkAllSizes() {
    const auto clockOf = [](const clockface::Options& chosen, const std::wstring& date) {
        return [&chosen, &date](luardex::Size room) {
            return face(chosen, room, moment(2026, 12, 25, 14, 5, 9), true, date).view;
        };
    };
    int state = 0;
    for (const bool hour24 : {true, false})
        for (const bool seconds : {false, true})
            for (const auto& cities : {std::vector<std::wstring>{}, {L"ロンドン"}, {L"サンフランシスコ", L"どこにもない町"}})
                for (const auto* date : {&longDate, &englishDate}) {
                    clockface::Options chosen;
                    for (const auto& name : cities) chosen.cities.push_back({name, clockface::findZone(name)});
                    chosen.hour24 = hour24;
                    chosen.seconds = seconds;
                    nothingLost("clock, state " + std::to_string(state), clockOf(chosen, *date),
                        [&](const dx::ViewNode& view) { return clockFacts(view, chosen); }, state % 12 == 11);
                    ++state;
                }

    // Months of four, five and six weeks.
    for (const Date date : {Date{2026, 2, 15}, Date{2026, 12, 25}, Date{2026, 8, 31}})
        for (const bool monday : {false, true})
            nothingLost("calendar " + std::to_string(date.month) + (monday ? " from Monday" : " from Sunday"),
                [&](luardex::Size room) { return calendarView(date, {}, monday, room, true); }, calendarFacts, true,
                date.month == 8 ? unnamedSixWeeks : unnamedWeek);
    nothingLost("calendar without grids",
        [](luardex::Size room) { return calendarView({2026, 12, 25}, {}, false, room, false); }, calendarFacts, false,
        unnamedWeek);

    for (const auto share : {0.4, 1.0, -1.0})
        for (const double total : {32.0, 1024.0, 0.0})
            for (const bool charts : {true, false}) {
                usageview::Reading reading;
                for (int index = 0; index < 8; ++index)
                    reading.take(share < 0 ? std::nullopt : std::optional<double>(share), total * 0.9, total);
                nothingLost("usage " + std::to_string(share) + " of " + std::to_string(total) + (charts ? "" : " bars"),
                    [&](luardex::Size room) { return usageview::draw(reading, room, charts); }, usageFacts,
                    share == 1.0 && total == 32, memoryFirst);
            }

    for (const int engines : {0, 2, 3, 8})
        for (const double memory : {0.0, 200000.0 * 1024 * 1024})
            for (const bool charts : {true, false}) {
                gpuview::Reading reading;
                GpuLoad load;
                load.busiest = 100;
                for (int index = 0; index < engines; ++index)
                    load.types.push_back({L"High Priority Compute " + std::to_wstring(index), 100.0 - index});
                for (int index = 0; index < 8; ++index) reading.take(false, false, load, memory);
                nothingLost("gpu with " + std::to_string(engines) + (memory > 0 ? " and memory" : "") +
                        (charts ? "" : " bars"),
                    [&](luardex::Size room) { return gpuview::draw(reading, room, charts); }, gpuFacts,
                    engines == 8 && memory > 0);
                if (engines == 8 && memory > 0)
                    fitsEverywhere("gpu", [&](luardex::Size room) { return gpuview::draw(reading, room, charts); });
            }
    usageview::Reading usage;
    for (int index = 0; index < 8; ++index) usage.take(1.0, 1020, 1024);
    for (const bool charts : {true, false})
        fitsEverywhere("usage", [&](luardex::Size room) { return usageview::draw(usage, room, charts); });

    for (const bool resting : {false, true})
        for (const bool running : {false, true}) {
            const auto shown = pomodoro(resting, running, running ? 12345 : 0);
            const auto draw = [&](luardex::Size room) { return pomoview::draw(shown, room); };
            nothingLost("pomodoro", draw, pomodoroFacts, running);
            if (!resting) fitsEverywhere("pomodoro", draw);
        }
    for (const auto& [count, goal] : {std::pair{0, 8}, std::pair{3, 8}, std::pair{8, 8}, std::pair{99, 16}}) {
        const auto draw = [count, goal](luardex::Size room) { return waterview::draw(count, goal, room); };
        nothingLost("water " + std::to_string(count), draw, waterFacts, count == 8);
        if (count == 3 || count == 99) fitsEverywhere("water", draw);
    }
    const std::vector<std::optional<DriveSummary>> disks{std::nullopt, DriveSummary{}, drivesOf(1, false),
        drivesOf(2, false), drivesOf(2, true), drivesOf(4, false), drivesOf(4, true)};
    int disk = 0;
    for (const auto& drives : disks) {
        for (const auto& [power, network] : {std::pair{mains, online}, std::pair{flat, offline},
                std::pair{asking, Network{}}, std::pair{Power{L"unknown", {}}, Network{L"local", false}}}) {
            const auto draw = [&](luardex::Size room) { return statusview::draw(drives, power, network, room); };
            nothingLost("status with drives " + std::to_string(disk), draw, statusFacts, disk == 4);
            // Nothing read, two drives, and the warning with and without more drives; on mains and on a low battery.
            if ((disk == 1 || disk == 3 || disk == 4 || disk == 6) && (power == mains || power == flat))
                fitsEverywhere("status", draw);
        }
        ++disk;
    }
    if (losses) {
        std::fprintf(stderr, "failed: a larger widget tells less, %d times\n", losses);
        std::exit(1);
    }
}

// Where the host draws taller rows, a large calendar and a large forecast use what room is left for them. At every
// size they show what they show on a host without them, and all of it still fits.
void checkTallRows() {
    const long long now = fetchedAt + 60;
    const auto calendar = [](luardex::Size room, bool tall) {
        std::optional<YearMonth> viewed;
        return monthview::draw({2026, 8, 31}, viewed, false, room, true, tall); // Six weeks.
    };
    const auto weather = [&](luardex::Size room, bool tall) {
        return weatherview::draw(forecast(), now, room, true, nullptr, tall);
    };
    // The height that the taller form asks for, 0 where it asks for none. It is otherwise the usual form.
    const auto asked = [](const luardex::View& usual, const luardex::View& tall) {
        std::wstring text(tall.result().Stringify());
        constexpr std::wstring_view key = L",\"rowHeight\":";
        const auto at = text.find(key);
        int high = 0;
        if (at != std::wstring::npos) {
            size_t end = at + key.size();
            high = std::stoi(text.substr(end));
            while (end < text.size() && text[end] >= L'0' && text[end] <= L'9') ++end;
            text.erase(at, end - at);
        }
        require(text == std::wstring(usual.result().Stringify()), "taller rows change nothing else");
        return high;
    };
    for (int width = 120; width <= 480; width += 8)
        for (int height = 48; height <= 480; height += 8) {
            const auto room = roomOf(width, height);
            const auto month = calendar(room, true);
            const int rows = asked(calendar(room, false), month);
            require(!rows || viewButton(hostRead(month), L"prev"), "only a large calendar has taller rows");
            if (rows) fits(month, width, height, "a calendar with taller rows");
            const auto forecasted = weather(room, true);
            const int days = asked(weather(room, false), forecasted);
            const auto read = hostRead(forecasted); // The parts below point into it.
            const auto grids = partsOf(read, dx::ViewType::grid);
            require(!days || (grids.size() == 2 && grids[1]->cells.size() == size_t{7} * grids[1]->columns),
                "only a forecast with the hours and all seven days has taller rows");
            if (days) fits(forecasted, width, height, "a forecast with taller rows");
        }
    const auto most = roomOf(480, 480), declared = roomOf(320, 280);
    require(asked(calendar(most, false), calendar(most, true)) == 48, "the tallest rows of a calendar");
    require(asked(calendar(declared, false), calendar(declared, true)) == 29, "a calendar as it is placed");
    require(asked(weather(most, false), weather(most, true)) > 36, "a large forecast");
    const auto placed = roomOf(280, 320);
    require(!asked(weather(placed, false), weather(placed, true)), "a forecast as it is placed, five days of it");
}

bool alpha8NodeAllowed(const dx::ViewNode& node) {
    using dx::ViewType;
    if (node.type == ViewType::image || node.type == ViewType::field || node.type == ViewType::grid ||
        node.type == ViewType::chart) return false;
    if (node.type == ViewType::slider && !node.valueShown) return false;
    return std::all_of(node.children.begin(), node.children.end(), alpha8NodeAllowed);
}

void checkCrossVersionCompat() {
    const std::pair<int, int> commonSizes[]{{120, 48}, {240, 112}, {260, 230}, {280, 240}, {320, 280}, {480, 480}};
    const auto checkAlpha8 = [&](const luardex::View& view, int width, int height, const char* what, int below = 0,
                                 bool low = false) {
        require(alpha8NodeAllowed(hostRead(view)), what);
        fits(view, width, height, what, below, low);
    };

    usageview::Reading usage;
    for (int index = 0; index < 8; ++index) usage.take(0.4, 12, 32);
    gpuview::Reading gpu;
    GpuLoad load;
    load.busiest = 42;
    load.types = {{L"3D", 42}, {L"VideoDecode", 12}};
    for (int index = 0; index < 8; ++index) gpu.take(false, false, load, 512.0 * 1024 * 1024);

    // Alpha.8 feature set: no view-grid, no view-chart, no view-row-height, no view-slider-value.
    for (const auto& [width, height] : commonSizes) {
        const auto room = roomOf(width, height);
        checkAlpha8(face(options(), room, moment(2026, 12, 25, 14, 5, 9), false).view, width, height,
            "alpha.8 clock", clockface::below);
        checkAlpha8(face(options({L"ロンドン", L"ホノルル"}), room, moment(2026, 12, 25, 14, 5, 9), false).view,
            width, height, "alpha.8 clock with cities");
        checkAlpha8(calendarView({2026, 12, 25}, {}, false, room, false), width, height, "alpha.8 calendar");
        checkAlpha8(weatherview::draw(forecast(), fetchedAt + 60, room, false), width, height, "alpha.8 weather");
        const auto cpuView = usageview::draw(usage, room, false);
        require(countOf(hostRead(cpuView), dx::ViewType::chart) == 0, "alpha.8 usage has no chart");
        checkAlpha8(cpuView, width, height, "alpha.8 usage");
        const auto gpuView = gpuview::draw(gpu, room, false);
        require(countOf(hostRead(gpuView), dx::ViewType::chart) == 0, "alpha.8 gpu has no chart");
        checkAlpha8(gpuView, width, height, "alpha.8 gpu");
        checkAlpha8(pomoview::draw(pomodoro(false, true), room), width, height, "alpha.8 pomodoro", 0, room.height < 34);
        checkAlpha8(waterview::draw(3, 8, room), width, height, "alpha.8 hydration", 0, room.height < 34);
        checkAlpha8(statusview::draw(drivesOf(2, false), mains, online, room), width, height, "alpha.8 status", 0,
            room.height < 34);
    }

    // Pre-#466 feature set: view-grid without view-row-height.
    const std::pair<int, int> pre466Sizes[]{{120, 48}, {240, 112}, {260, 230}, {320, 280}, {480, 480}};
    const auto checkNoRowHeight = [](const luardex::View& view, int width, int height, const char* what) {
        require(std::wstring(view.result().Stringify()).find(L"\"rowHeight\"") == std::wstring::npos, what);
        const auto read = hostRead(view);
        for (const auto* grid : partsOf(read, dx::ViewType::grid)) require(grid->value == 0, what);
        fits(view, width, height, what);
    };
    for (const auto& [width, height] : pre466Sizes) {
        const auto room = roomOf(width, height);
        checkNoRowHeight(calendarView({2026, 12, 25}, {}, false, room, true), width, height, "pre-#466 calendar 5w");
        checkNoRowHeight(calendarView({2026, 8, 31}, {}, false, room, true), width, height, "pre-#466 calendar 6w");
        checkNoRowHeight(weatherview::draw(forecast(), fetchedAt + 60, room, true), width, height, "pre-#466 weather");
    }

    // Simulate a pre-#466 host skipping the unknown "rowHeight" key emitted by a tall-row-enabled sample.
    const auto stripRowHeightAndCheck = [](const luardex::View& tall, const char* what) {
        std::wstring json(tall.result().Stringify());
        constexpr std::wstring_view key = L",\"rowHeight\":";
        const auto at = json.find(key);
        require(at != std::wstring::npos, what);
        size_t end = at + key.size();
        while (end < json.size() && json[end] >= L'0' && json[end] <= L'9') ++end;
        json.erase(at, end - at);
        std::wstring error;
        const auto parsed = dx::parsePluginView(winrt::Windows::Data::Json::JsonObject::Parse(json), error);
        require(parsed.has_value(), what);
        const auto grids = partsOf(*parsed, dx::ViewType::grid);
        require(!grids.empty(), what);
        for (const auto* grid : grids) require(grid->value == 0, what);
        for (const int dpi : {96, 120, 168}) {
            const int across = scaled(480, dpi) - 2 * scaled(dx::widgetPadding, dpi);
            const int down = scaled(480, dpi) - 2 * scaled(dx::widgetPadding, dpi);
            const auto layout = dx::layoutPluginView(*parsed, across, hostSizes(dpi));
            require(layout.height <= down + (dpi == 96 ? 0 : scaled(6, dpi)), what);
        }
    };
    const auto largeRoom = roomOf(480, 480);
    std::optional<YearMonth> viewed;
    stripRowHeightAndCheck(monthview::draw({2026, 8, 31}, viewed, false, largeRoom, true, true),
        "calendar with rowHeight stripped");
    stripRowHeightAndCheck(weatherview::draw(forecast(), fetchedAt + 60, largeRoom, true, nullptr, true),
        "weather with rowHeight stripped");
}

void checkNextDay() {
    const auto next = [](std::wstring_view name, SYSTEMTIME utc) {
        const auto there = zone(name);
        return monthview::nextDay(ticks(utc), &there);
    };
    constexpr unsigned long long second = 10'000'000ull;
    require(next(L"東京", moment(2026, 12, 31, 14, 59, 59)) == ticks(moment(2026, 12, 31, 15)), "a second before midnight");
    require(next(L"東京", moment(2026, 12, 31, 15)) == ticks(moment(2027, 1, 1, 15)), "at midnight, the one after");
    require(next(L"東京", moment(2028, 2, 28, 15)) == ticks(moment(2028, 2, 29, 15)), "into the day after a leap day");
    // In New York 8 March 2026 has 23 hours and 1 November has 25.
    require(next(L"ニューヨーク", moment(2026, 3, 8, 5)) - ticks(moment(2026, 3, 8, 5)) == 23 * 3600 * second,
        "a day of 23 hours");
    require(next(L"ニューヨーク", moment(2026, 11, 1, 4)) - ticks(moment(2026, 11, 1, 4)) == 25 * 3600 * second,
        "a day of 25 hours");
    // A PC that does not adjust for summer time: its clock, not the rules of its zone, says when the day ends.
    constexpr long long hour = 3600 * 10'000'000LL;
    const auto newYork = zone(L"ニューヨーク");
    const auto evening = ticks(moment(2026, 7, 10, 3, 30));
    require(monthview::nextDay(evening, &newYork, -4 * hour) == ticks(moment(2026, 7, 10, 4)), "as the rules say");
    require(monthview::nextDay(evening, &newYork, -5 * hour) == ticks(moment(2026, 7, 10, 5)), "as the PC says");
    // In Cuba summer time begins at midnight, so 8 March 2026 has no 00:00 and begins at 01:00.
    require(next(L"Cuba Standard Time", moment(2026, 3, 7, 17)) == ticks(moment(2026, 3, 8, 5)), "no midnight");
}

void checkAlarm() {
    std::atomic<int> woken = 0, asked = 0;
    const auto now = [] {
        FILETIME file{};
        GetSystemTimeAsFileTime(&file);
        return static_cast<unsigned long long>(file.dwHighDateTime) << 32 | file.dwLowDateTime;
    };
    monthview::Alarm alarm([&] {
        // The first moment is a little way off, the next ones an hour.
        return now() + (asked++ ? 36'000'000'000ull : 3'000'000ull);
    }, [&] { ++woken; });
    require(!alarm.running() && !alarm.window(), "nothing before it is started");
    const auto until = [&](int count) {
        for (int step = 0; step < 500 && woken < count; ++step) Sleep(10);
        return woken >= count;
    };
    for (int round = 0; round < 2; ++round) {
        woken = 0;
        asked = 0;
        alarm.start();
        alarm.start();
        require(until(1) && alarm.running(), "wakes at the moment");
        HWND window = alarm.window();
        // Top level, not a message-only window: only those are told that the time was changed.
        require(window && !IsWindowVisible(window) && GetAncestor(window, GA_PARENT) == GetDesktopWindow(),
            "with a hidden window");
        Sleep(200);
        for (int step = 0; step < 500 && asked < 2; ++step) Sleep(10);
        require(woken == 1 && asked == 2, "and then waits for the next");
        DWORD_PTR ignored{};
        const auto tell = [&](UINT message, WPARAM word) {
            require(SendMessageTimeoutW(window, message, word, 0, SMTO_BLOCK, 5000, &ignored) != 0, "told");
        };
        tell(WM_SETTINGCHANGE, 0);
        tell(WM_POWERBROADCAST, PBT_APMPOWERSTATUSCHANGE);
        Sleep(200);
        require(woken == 1, "other news do not wake it");
        tell(WM_TIMECHANGE, 0);
        require(until(2), "a change of the clock wakes it");
        tell(WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC);
        require(until(3), "and a return from sleep");
        alarm.stop();
        require(!alarm.running() && !alarm.window() && !IsWindow(window), "stopping takes all of it away");
        alarm.stop();
    }
}
}

// "sizes" runs only what takes every size a widget can be given.
int main(int count, char** arguments) {
    winrt::init_apartment();
    if (count > 1 && std::strcmp(arguments[1], "sizes") == 0) {
        checkAllSizes();
        winrt::uninit_apartment();
        return 0;
    }
    checkNewSizesAsBefore();
    checkShapesKept();
    checkSizesFixed();
    checkClockAsBefore();
    checkClockDateAsBefore();
    checkCityOffsets();
    checkClockSizes();
    checkClockDates();
    checkZones();
    checkClockSizesAll();
    checkUsage();
    checkGpu();
    checkWeather();
    checkWeatherDays();
    checkWeatherAbroad();
    checkWeatherWake();
    checkMonths();
    checkCalendar();
    checkMonthReached();
    checkTallRows();
    checkCrossVersionCompat();
    checkNextDay();
    checkAlarm();
    winrt::uninit_apartment();
    return 0;
}
