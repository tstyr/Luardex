// A widget with a counter, a button and an event subscription.
#include "luardex_data.h"
#include "luardex_plugin.h"

int main() {
    int count = 0;
    std::wstring theme = L"unknown theme";
    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        luardex::Items items;
        items.text(theme).number(count, L"clicks").button(L"add", L"Add one").button(L"reset", L"Reset");
        return items;
    };
    plugin.action = [&](std::wstring_view id) {
        if (id == L"add") ++count;
        else if (id == L"reset") count = 0;
        else return;
        luardex::invalidate();
    };
    // Delivered only with the "events:theme" permission in plugin.json.
    plugin.event = luardex::onEvents({.theme = [&](const luardex::Theme& now) {
        theme = now.light ? L"light theme" : L"dark theme";
        luardex::invalidate();
    }});
    return luardex::run(plugin);
}
