// A widget to try the controls on: a slider, buttons and a progress bar. It counts glasses of water and starts
// again each day. It keeps nothing on disk and never wakes by itself; the day changes at the next draw.
#include "luardex_plugin.h"
#include "view.h"
#include <windows.h>
#include <algorithm>

namespace {
unsigned today() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return now.wYear * 10000u + now.wMonth * 100u + now.wDay;
}
}

int main() {
    int count = 0, goal = 8;
    unsigned day = today();
    const auto roll = [&] {
        if (const auto now = today(); now != day) {
            day = now;
            count = 0;
        }
    };

    luardex::Plugin plugin;
    plugin.widget = [&](std::wstring_view, const luardex::JsonObject&) {
        roll();
        return waterview::draw(count, goal, luardex::widgetSize().value_or(luardex::Size{232, 168}));
    };
    plugin.input = [&](const luardex::Input& input) {
        roll();
        if (input.id == L"plus" && count < 99) ++count;
        else if (input.id == L"minus" && count > 0) --count;
        else if (input.id == L"goal" && input.number) goal = static_cast<int>(*input.number);
        else return;
        luardex::invalidate();
    };
    return luardex::run(plugin);
}
