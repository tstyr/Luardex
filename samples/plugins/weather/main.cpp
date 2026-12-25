// The weather the application holds, as a desktop widget: now, the hours to come and the days, as far as there
// is room. It asks nobody over the network. It is drawn again when the application sends another forecast, and
// wakes once by itself when the one it has turns old while it is shown.
#include "screen.h"
#include "luardex_data.h"
#include "luardex_refresher.h"
#include <chrono>

namespace {
long long secondsNow() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
}

int main() {
    std::optional<luardex::Weather> weather; // Nothing until the host sends it. Kept out of every log.
    bool shown = false, grid = false;
    long long dueAt = 0; // When the timer is set to wake; 0: it is off.
    luardex::Refresher aging;
    const auto off = [&] {
        aging.stop();
        dueAt = 0;
    };

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) { grid = host.has(L"view-grid"); };
    plugin.event = luardex::onEvents({.weather = [&](const luardex::Weather& now) {
        weather = now;
        if (shown) luardex::invalidate();
    }});
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        const long long now = secondsNow();
        const long long due = shown && weather && weather->available && weather->fetched > 0 &&
            !weatherview::isOld(*weather, now) ? weather->fetched + weatherview::oldAfter : 0;
        if (!due) off();
        else if (due != dueAt) {
            dueAt = due;
            aging.start([due] {
                const long long left = due - secondsNow();
                return std::chrono::milliseconds(left > 0 ? left * 1000 + 500 : 24LL * 3600 * 1000);
            });
        }
        const auto room = luardex::widgetSize().value_or(luardex::Size{252, 292}); // The declared size.
        return weatherview::draw(weather, now, room, grid);
    };
    plugin.widgetState = [&](std::wstring_view, bool visible) {
        shown = visible;
        if (!visible) off(); // Nothing wakes for what is not on screen.
    };
    return luardex::run(plugin);
}
