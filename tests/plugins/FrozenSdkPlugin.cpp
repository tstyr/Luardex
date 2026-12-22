// Built against the SDK headers as they were before capability negotiation (sdk-v0, from commit 752a22f).
// The headers there are not to be updated: this stands for every plugin that was already built.
#include "luardex_plugin.h"

int main() {
    bool greeted = false;
    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        luardex::Items items;
        items.text(greeted ? L"Changed" : L"Frozen").button(L"greet", L"Greet");
        return items;
    };
    plugin.action = [&](std::wstring_view id) {
        if (id == L"greet") {
            greeted = true;
            luardex::invalidate();
        }
    };
    return luardex::run(plugin);
}
