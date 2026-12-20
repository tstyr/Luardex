// Hello World: a top bar module with an icon, a line of text and a button.
#include "luardex_plugin.h"

int main() {
    bool greeted = false;
    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        luardex::Items items;
        items.icon(L'\uE76E').text(greeted ? L"こんにちは" : L"Hello").button(L"greet", greeted ? L"Again" : L"Greet");
        return items;
    };
    plugin.action = [&](std::wstring_view id) {
        if (id != L"greet") return;
        greeted = !greeted;
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
