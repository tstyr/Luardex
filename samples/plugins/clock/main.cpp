// A desktop clock. It wakes once a minute, or once a second while seconds are shown, and only while it is on
// screen. What it shows at each size, and the times of other cities, are in face.h.
#include "face.h"
#include "luardex_data.h"
#include "luardex_plugin.h"
#include "luardex_refresher.h"
#include <map>

int main() {
    bool shown = false, seconds = false, grid = false;
    std::map<std::wstring, std::optional<DYNAMIC_TIME_ZONE_INFORMATION>> zones; // By the name that was typed.
    luardex::Refresher clock;
    const auto tick = [&] {
        clock.start([fine = seconds] {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            const int wait = fine ? 1000 - now.wMilliseconds : 60000 - now.wSecond * 1000 - now.wMilliseconds;
            return std::chrono::milliseconds(wait + 20);
        });
    };

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) { grid = host.has(L"view-grid"); };
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject& settings) {
        const luardex::Settings chosen(settings);
        clockface::Options options;
        options.seconds = chosen.flag(L"seconds");
        options.hour24 = chosen.flag(L"hour24", true);
        options.date = chosen.flag(L"date", true);
        options.detail = chosen.flag(L"detail", true);
        const bool simple = luardex::widgetStyle() == L"simple"; // Only the time, whatever the settings say.
        if (simple) options.date = options.detail = false;
        for (const auto* key : {L"city1", L"city2"}) {
            if (simple) break;
            clockface::City city{chosen.text(key), {}};
            if (!city.name.empty()) {
                auto found = zones.find(city.name);
                if (found == zones.end()) {
                    if (zones.size() > 16) zones.clear(); // Names that were typed and replaced.
                    found = zones.emplace(city.name, clockface::findZone(city.name)).first;
                }
                city.zone = found->second;
            }
            options.cities.push_back(std::move(city));
        }
        // The clock of this PC as Windows shows it, also where it does not adjust for summer time. The two are
        // read within the same second, for the differences to the cities.
        SYSTEMTIME utc{}, now{}, after{};
        do {
            GetSystemTime(&utc);
            GetLocalTime(&now);
            GetSystemTime(&after);
        } while (after.wSecond != utc.wSecond);
        wchar_t date[64]{};
        if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, &now, nullptr, date, 64, nullptr)) date[0] = 0;
        const auto room = luardex::widgetSize().value_or(luardex::Size{212, 84}); // The declared size.
        auto face = clockface::draw(now, utc, date, options, room, grid);
        if (face.seconds != seconds) {
            seconds = face.seconds;
            if (shown) tick();
        }
        return face.view;
    };
    plugin.widgetState = [&](std::wstring_view, bool visible) {
        shown = visible;
        if (visible) tick();
        else clock.stop();
    };
    return luardex::run(plugin);
}
