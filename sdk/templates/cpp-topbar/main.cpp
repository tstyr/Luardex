#include "luardex_plugin.h"

int main() {
    bool greeted = false;
    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        luardex::Items items;
        items.text(greeted ? L"\u3053\u3093\u306b\u3061\u306f" : L"Hello").button(L"greet", L"Greet");
        return items;
    };
    plugin.action = [&](std::wstring_view id) {
        if (id == L"greet") {
            greeted = !greeted;
            luardex::invalidate();
        }
    };
    return luardex::run(plugin);
}
