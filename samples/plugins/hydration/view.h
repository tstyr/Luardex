#pragma once
// What the water widget shows, apart from the program so that CTest can set the count and the room.
#include "luardex_plugin.h"
#include <algorithm>
#include <string>

namespace waterview {
inline luardex::View draw(int count, int goal, luardex::Size) {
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
}
}
