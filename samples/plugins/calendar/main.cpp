// A month on the desktop, with today marked. It reaches no calendar service. It wakes at the end of the day, and
// when the clock was changed or the PC woke, and only while it is on screen. What it shows at each size is in
// month.h, and the waking in alarm.h.
#include "alarm.h"
#include "month.h"
#include "luardex_data.h"
#include "luardex_plugin.h"

namespace {
monthview::Date today() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return {now.wYear, now.wMonth, now.wDay};
}
// How far the clock of this PC, as GetLocalTime reads it, is ahead of UTC right now.
long long ahead() {
    FILETIME utc{}, local{};
    GetSystemTimeAsFileTime(&utc);
    if (!FileTimeToLocalFileTime(&utc, &local)) return 0;
    const auto ticks = [](const FILETIME& time) {
        return static_cast<long long>(static_cast<unsigned long long>(time.dwHighDateTime) << 32 | time.dwLowDateTime);
    };
    return ticks(local) - ticks(utc);
}
unsigned long long moment() {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    return static_cast<unsigned long long>(now.dwHighDateTime) << 32 | now.dwLowDateTime;
}
}

int main() {
    bool grid = false, tallRows = false;
    std::optional<monthview::YearMonth> viewed;
    monthview::Alarm alarm([] { return monthview::nextDay(moment(), nullptr, ahead()); }, [] { luardex::invalidate(); });

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) {
        grid = host.has(L"view-grid");
        tallRows = host.has(L"view-row-height");
    };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject& settings) {
        const bool monday = luardex::Settings(settings).text(L"week-start") == L"月曜";
        const auto room = luardex::widgetSize().value_or(luardex::Size{292, 252}); // The declared size.
        return monthview::draw(today(), viewed, monday, room, grid, tallRows);
    };
    plugin.input = [&](const luardex::Input& input) {
        if (monthview::turn(input.id, viewed, today())) luardex::invalidate();
    };
    plugin.widgetState = [&](std::wstring_view, bool shown) {
        if (shown) alarm.start();
        else alarm.stop();
    };
    return luardex::run(plugin);
}
