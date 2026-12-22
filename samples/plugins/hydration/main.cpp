// A widget to try the controls on: a slider, buttons and a progress bar. It counts glasses of water and starts
// again each day. It keeps nothing on disk and never wakes by itself; the day changes at the next draw.
#include "luardex_plugin.h"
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
        luardex::View view;
        auto head = view.row();
        head.icon(L'\uEB42', {}, L"水").text(L"水分補給", L"strong").spacer();
        if (count >= goal) head.badge(L"達成", L"accent");
        view.progress(std::min(1.0, static_cast<double>(count) / goal),
            std::to_wstring(count) + L" / " + std::to_wstring(goal) + L" 杯");
        auto buttons = view.row();
        buttons.button(L"minus", L"戻す", 0, count == 0).button(L"plus", L"1 杯飲んだ", 0, count >= 99);
        view.slider(L"goal", L"目標（杯）", goal, 4, 16, 1);
        return view;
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
