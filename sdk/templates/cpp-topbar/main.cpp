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
    plugin.event = [&](std::wstring_view name, const luardex::JsonObject& data) {
        if (name == luardex::themeChanged) light = data.GetNamedBoolean(L"light");
        if (name == luardex::settingsChanged) {
            greeting = data.GetNamedObject(L"values").GetNamedString(L"greeting");
            if (greeting.empty()) greeting = L"Hello";
        }
    };
    return luardex::run(plugin);
}
