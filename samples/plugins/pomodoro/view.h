#pragma once
// What the Pomodoro widget and panel show. The timer is not read here: what it says is handed in with the room,
// so that CTest can set both.
#include "luardex_plugin.h"
#include <string>

namespace pomoview {
struct Shown {
    bool resting = false, running = false;
    long long left = 0, total = 0; // Seconds.
    int finished = 0;
};

inline std::wstring two(long long value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); }

inline luardex::View draw(const Shown& shown, luardex::Size) {
    const auto left = shown.left, total = shown.total;
    luardex::View view;
    auto head = view.row();
    head.text(shown.resting ? L"休憩" : L"作業", L"strong").spacer()
        .badge(shown.running ? L"実行中" : L"停止中", shown.running ? L"accent" : L"neutral");
    view.text(two(left / 60) + L":" + two(left % 60), L"title");
    view.progress(total > 0 && left <= total ? static_cast<double>(total - left) / total : 0);
    auto buttons = view.row();
    buttons.button(L"toggle", shown.running ? L"一時停止" : L"開始").button(L"reset", L"最初から")
        .button(L"skip", L"次へ");
    view.label(L"終えた作業 " + std::to_wstring(shown.finished) + L" 回");
    return view;
}
}
