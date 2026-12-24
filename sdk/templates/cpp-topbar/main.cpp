#include "luardex_data.h"
#include "luardex_plugin.h"

int main() {
    bool greeted = false, light = false;
    std::wstring greeting = L"Hello";
    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        luardex::Items items;
        items.text(greeted ? L"\u3053\u3093\u306b\u3061\u306f" : greeting).button(L"greet", light ? L"Greet (light)" : L"Greet");
        return items;
    };
    plugin.action = [&](std::wstring_view id) {
        if (id == L"greet") {
            greeted = !greeted;
            luardex::invalidate();
        }
    };
    // The host draws again on its own after both.
    plugin.event = luardex::onEvents({
        .settings = [&](const luardex::Settings& values) {
            greeting = values.text(L"greeting");
            if (greeting.empty()) greeting = L"Hello";
        },
        .theme = [&](const luardex::Theme& now) { light = now.light; }, // Needs the permission events:theme.
    });
    return luardex::run(plugin);
}
