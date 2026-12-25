// The clock, monitor, weather and calendar samples: what each shows at a size and without values, dates and time
// zones, and that nothing is cut off at any size a widget can be given. The views are read and laid out by the
// code of the application, with sizes of text as generous as the faces the settings offer. No window is shown,
// but the alarm of the calendar makes its hidden one. Nothing goes to the network.
#include "../samples/plugins/calendar/alarm.h"
#include "../samples/plugins/calendar/month.h"
#include "../samples/plugins/clock/face.h"
#include "../samples/plugins/gpu-monitor/view.h"
#include "../samples/plugins/system-monitor/view.h"
#include "../samples/plugins/weather/screen.h"
#include "plugins/plugin_view.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace {
void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}

// The host's sizes, written here apart from the estimates of the samples: the widths of Meiryo UI, the widest
// of the faces offered, and the line heights of Noto Sans JP, the tallest.
int wide(std::wstring_view text, int size) {
    double total = 0;
    for (const wchar_t c : text)
        total += c >= 0x2000 ? 1.0 : c == L' ' || c == L':' || c == L'.' ? 0.35 : c == L'M' || c == L'W' ? 1.05 :
            c == L'm' ? 1.03 : c == L'%' ? 1.14 : c >= L'0' && c <= L'9' ? 0.68 : 0.64;
    return static_cast<int>(std::ceil(total * size));
}
int fontSize(const dx::ViewNode& node) {
    if (node.type == dx::ViewType::label) return 12;
    return node.type == dx::ViewType::text && node.style == dx::ViewStyle::title ? 20 : 14;
}
int lineHeight(int size) { return size == 20 ? 29 : size == 14 ? 21 : 18; }
std::wstring numberText(const dx::ViewNode& node) {
    return std::to_wstring(std::llround(node.value)) + node.text;
}
int naturalWidth(const dx::ViewNode& node) {
    if (node.type == dx::ViewType::icon) return 22;
    if (node.type == dx::ViewType::number) return wide(numberText(node), 14);
    if (node.type == dx::ViewType::button) return wide(node.text, 14) + 28 + (node.glyph ? 24 : 0);
    return wide(node.text, fontSize(node));
}
dx::ViewMetrics hostSizes() {
    dx::ViewMetrics sizes; // As App::viewMetrics makes them at 96 DPI, with the tallest caption.
    sizes.gap = 8;
    sizes.cardPadding = 12;
    sizes.caption = 20;
    sizes.control = 34;
    sizes.slider = 30;
    sizes.progress = 6;
    sizes.listRow = 36;
    sizes.cell = 26;
    sizes.measure = [](const dx::ViewNode& node, int width) {
        if (node.type == dx::ViewType::icon) return SIZE{22, 22};
        if (node.type == dx::ViewType::button) return SIZE{naturalWidth(node), 34};
        const int across = naturalWidth(node), room = std::max(1, width);
        const int lines = node.type == dx::ViewType::number ? 1 : std::max(1, (across + room - 1) / room);
        return SIZE{std::min(across, width), lines * lineHeight(fontSize(node))};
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

// Only these sentences are meant to wrap; their height is counted like any other.
bool mayWrap(const std::wstring& text) {
    for (const auto* words : {L"天気", L"本体", L"更新できていません", L"GPU の使用量"})
        if (text.find(words) != std::wstring::npos) return true;
    return false;
}

// Nothing of the view is cut off in the room a widget of this size has.
void fits(const luardex::View& view, luardex::Size room, const char* what, int width, int height) {
    const auto read = hostRead(view);
    const auto layout = dx::layoutPluginView(read, room.width, hostSizes());
    const auto fail = [&](const char* why, const std::wstring& text) {
        std::fprintf(stderr, "failed: %s at %dx%d: %s (%ls), %d of %d high\n", what, width, height, why, text.c_str(),
            layout.height, room.height);
        std::exit(1);
    };
    // One line of 14 is 21 high in Noto Sans JP, a unit more than the room at the smallest height. It is drawn all
    // the same: a widget is clipped at its own edges, 14 below the room.
    if (layout.height > std::max(room.height, lineHeight(14))) fail("too tall", {});
    for (const auto& part : layout.parts) {
        const auto& node = *part.node;
        const int box = part.box.right - part.box.left;
        switch (node.type) {
        case dx::ViewType::text: case dx::ViewType::label:
            if (naturalWidth(node) > box && !mayWrap(node.text)) fail("a line that does not fit", node.text);
            break;
        case dx::ViewType::number: case dx::ViewType::button: case dx::ViewType::icon:
            if (naturalWidth(node) > box) fail("a part that does not fit", node.text);
            break;
        case dx::ViewType::grid:
            for (const auto& cell : node.cells)
                if (wide(cell.text, 14) > box / node.columns) fail("a cell that does not fit", cell.text);
            break;
        case dx::ViewType::progress: case dx::ViewType::chart:
            if (!node.text.empty() && wide(node.text, 12) + 8 + wide(L"100%", 12) > box)
                fail("a caption that does not fit", node.text);
            break;
        default: break;
        }
    }
}

// Every size that arranging on screen can give a widget, and the smallest and largest it may have.
template <class Draw>
void everySize(const char* what, const Draw& draw) {
    std::vector<int> widths, heights;
    for (int width = 120; width < 480; width += 8) widths.push_back(width);
    for (int height = 48; height < 480; height += 8) heights.push_back(height);
    widths.push_back(480);
    heights.push_back(480);
    for (const int width : widths)
        for (const int height : heights) {
            const auto size = dx::widgetPartsRoom(width, height);
            const luardex::Size room{size.width, size.height};
            fits(draw(room), room, what, width, height);
        }
}
luardex::Size roomOf(int width, int height) {
    const auto size = dx::widgetPartsRoom(width, height);
    return {size.width, size.height};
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
    const auto found = clockface::findZone(name);
    require(found.has_value(), "Windows knows the time zone");
    return *found;
}

// The clock.

const std::wstring longDate = L"2026年12月25日";

clockface::Face face(const clockface::Options& options, luardex::Size room, SYSTEMTIME now = moment(2026, 12, 25, 14, 5, 9),
    bool grid = true) {
    SYSTEMTIME utc{};
    static const auto tokyo = zone(L"東京"); // Looked up once: the list of Windows is long to walk.
    require(TzSpecificLocalTimeToSystemTimeEx(&tokyo, &now, &utc) != FALSE, "the moment of a time in Tokyo");
    return clockface::draw(now, utc, longDate, options, room, grid);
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
            everySize("clock", [&](luardex::Size room) { return face(chosen, room).view; });
        }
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
        everySize("weather, long", [&](luardex::Size room) { return weatherview::draw(hard, at, room, true); });
        everySize("weather, empty", [&](luardex::Size room) { return weatherview::draw(empty, at, room, true); });
    }
    everySize("weather, waiting", [&](luardex::Size room) { return weatherview::draw(std::nullopt, now, room, true); });
    everySize("weather, none", [&](luardex::Size room) { return weatherview::draw(luardex::Weather{}, now, room, true); });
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

void checkCalendar() {
    const Date today{2026, 12, 25};
    const auto cellsOf = [](const dx::ViewNode& view) { return partsOf(view, dx::ViewType::grid).at(0)->cells; };
    const auto marked = [](const std::vector<dx::ViewCell>& cells) {
        std::wstring found;
        for (const auto& cell : cells)
            if (cell.tone == dx::ViewTone::accent) found += cell.text;
        return found;
    };

    const auto large = hostRead(monthview::draw(today, {}, false, {284, 252}, true));
    require(says(large, L"2026年12月") && textsOf(large, dx::ViewType::button) == std::vector<std::wstring>({L"前月", L"翌月"}),
        "the month with the buttons to turn it");
    const auto cells = cellsOf(large);
    require(cells.size() == 7 + 2 + 31 && cells[0].text == L"日" && cells[0].tone == dx::ViewTone::danger &&
        cells[6].text == L"土" && cells[6].tone == dx::ViewTone::warning && marked(cells) == L"25", "today is marked");
    require(cells[13].text == L"5" && cells[13].tone == dx::ViewTone::warning && cells[14].text == L"6" &&
        cells[14].tone == dx::ViewTone::danger, "the weekend has its colours");
    const auto monday = cellsOf(hostRead(monthview::draw(today, {}, true, {284, 252}, true)));
    require(monday[0].text == L"月" && monday[6].text == L"日" && monday[6].tone == dx::ViewTone::danger &&
        monday[8].text == L"1", "weeks can begin on Monday");

    std::optional<YearMonth> viewed;
    require(monthview::turn(L"next", viewed, today) && viewed == YearMonth{2027, 1}, "to the next month");
    const auto next = hostRead(monthview::draw(today, viewed, false, {284, 252}, true));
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
    const auto newYear = hostRead(monthview::draw({2027, 1, 1}, {}, false, {284, 252}, true));
    require(says(newYear, L"2027年1月") && marked(cellsOf(newYear)) == L"1", "a new year");
    require(marked(cellsOf(hostRead(monthview::draw({2028, 2, 29}, {}, false, {284, 252}, true)))) == L"29", "leap day");

    // The heights the host gives the parts: the buttons, the gap and the rows of the grid.
    require(heightOf(monthview::draw(today, {}, false, {284, 252}, true), {284, 252}) == 34 + 8 + 6 * 26, "five weeks");
    require(heightOf(monthview::draw({2026, 8, 1}, {}, false, {284, 252}, true), {284, 252}) == 34 + 8 + 7 * 26,
        "six weeks fill the declared size");

    // Sizes: the month, the week, the day.
    const auto other = std::optional<YearMonth>{YearMonth{2027, 3}};
    const auto middle = hostRead(monthview::draw(today, other, false, roomOf(280, 240), true));
    require(countOf(middle, dx::ViewType::button) == 0 && says(middle, L"2026年12月") && cellsOf(middle).size() > 14,
        "a middle one shows this month, without buttons");
    const auto week = hostRead(monthview::draw(today, {}, false, roomOf(240, 112), true));
    require(cellsOf(week).size() == 14 && marked(cellsOf(week)) == L"25" && cellsOf(week)[7].text == L"20" &&
        says(week, L"12月25日(金)"), "a low one shows the week");
    const auto turned = cellsOf(hostRead(monthview::draw({2027, 1, 1}, {}, true, roomOf(240, 112), true)));
    require(turned[7].text == L"28" && marked(turned) == L"1", "a week over the end of a year");
    const auto tiny = hostRead(monthview::draw(today, {}, false, roomOf(160, 96), true));
    require(countOf(tiny, dx::ViewType::grid) == 0 && says(tiny, L"12月25日") && says(tiny, L"金曜日"), "today alone");
    require(says(hostRead(monthview::draw(today, {}, false, roomOf(120, 48), true)), L"12/25(金)"), "the smallest");

    for (const Date date : {today, Date{2026, 8, 31}, Date{2028, 2, 29}, Date{2026, 11, 30}})
        for (const bool monday_ : {false, true})
            for (const auto& month : {std::optional<YearMonth>{}, std::optional<YearMonth>{YearMonth{2026, 8}}})
                everySize("calendar", [&](luardex::Size room) { return monthview::draw(date, month, monday_, room, true); });
    everySize("calendar without grids", [&](luardex::Size room) { return monthview::draw(today, {}, false, room, false); });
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

int main() {
    winrt::init_apartment();
    checkClockAsBefore();
    checkClockSizes();
    checkClockDates();
    checkZones();
    checkClockSizesAll();
    checkUsage();
    checkGpu();
    checkWeather();
    checkMonths();
    checkCalendar();
    checkNextDay();
    checkAlarm();
    winrt::uninit_apartment();
    return 0;
}
