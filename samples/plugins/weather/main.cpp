// The weather the application holds, as a desktop widget: now, the hours to come and the days, as far as there
// is room. It asks nobody over the network. It is drawn again when the application sends another forecast. While
// it is shown it also wakes by itself, once each, when that forecast turns old, when its hours may be past, and
// when a day begins at the city or on this PC.
#include "screen.h"
#include "luardex_data.h"
#include "wake.h"
#include <chrono>

namespace {
long long secondsNow() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
}

int main() {
    std::optional<luardex::Weather> weather; // Nothing until the host sends it. Kept out of every log.
    bool shown = false, grid = false, tallRows = false;
    weatherview::Wake aging([] { luardex::invalidate(); });

    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) {
        grid = host.has(L"view-grid");
        tallRows = host.has(L"view-row-height");
    };
    plugin.event = luardex::onEvents({.weather = [&](const luardex::Weather& now) {
        weather = now;
        if (shown) luardex::invalidate();
    }});
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        const long long now = secondsNow();
        // Set again at each drawing, so that a moment that came a little early is not lost.
        if (const long long due = shown && weather ? weatherview::nextWake(*weather, now) : 0) aging.at(due);
        else aging.off();
        const auto room = luardex::widgetSize().value_or(luardex::Size{252, 292}); // The declared size.
        return weatherview::draw(weather, now, room, grid, nullptr, tallRows);
    };
    plugin.widgetState = [&](std::wstring_view, bool visible) {
        shown = visible;
        if (!visible) aging.off(); // Nothing wakes for what is not on screen.
    };
    return luardex::run(plugin);
}
