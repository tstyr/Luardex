#pragma once
// What the Pomodoro widget and panel show in the room they have. The timer is not read here: what it says is
// handed in with the room, so that CTest can set both. A widget with less room leaves parts out, the buttons
// last, and a larger one never shows less than a smaller one.
#include "luardex_plugin.h"
#include <string>
#include <vector>

namespace pomoview {
struct Shown {
    bool resting = false, running = false;
    long long left = 0, total = 0; // Seconds.
    int finished = 0;
};

// The heights of the host's parts in DIP, taken generously.
inline constexpr int labelLine = 18, textLine = 21, headLine = 22, titleLine = 29, bar = 6, buttonLine = 34, gap = 8;

// The width of one line in a font of this size, as generous as the widest face the settings offer.
inline int textWidth(std::wstring_view text, int size) {
    int hundredths = 0;
    for (const wchar_t c : text) hundredths += c >= 0x2000 ? 106 : c == L' ' || c == L':' ? 40 : 68;
    return (hundredths * size + 99) / 100;
}

inline std::wstring two(long long value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); }

inline luardex::View draw(const Shown& shown, luardex::Size room) {
    struct Button {
        const wchar_t *id, *words;
        int width;
    };
    // Measured with the longest words it shows, so that starting and stopping moves nothing.
    const Button buttons[]{{L"toggle", shown.running ? L"一時停止" : L"開始", textWidth(L"一時停止", 14) + 28},
        {L"reset", L"最初から", textWidth(L"最初から", 14) + 28}, {L"skip", L"次へ", textWidth(L"次へ", 14) + 28}};
    const std::wstring time = two(shown.left / 60) + L":" + two(shown.left % 60);
    const std::wstring phase = shown.resting ? L"休憩" : L"作業";
    const std::wstring both = phase + L" " + time;
    const double share = shown.total > 0 && shown.left <= shown.total
        ? static_cast<double>(shown.total - shown.left) / shown.total : 0;

    // The buttons in rows of as many as fit side by side. The first row, with the one that starts and stops, is
    // shown however low the widget is.
    std::vector<std::vector<const Button*>> rows{{&buttons[0]}};
    int used = buttons[0].width;
    for (int index = 1; index < 3; ++index) {
        if (used + gap + buttons[index].width <= room.width) used += gap + buttons[index].width;
        else {
            rows.emplace_back();
            used = buttons[index].width;
        }
        rows.back().push_back(&buttons[index]);
    }
    const auto addButtons = [](luardex::View& row, const std::vector<const Button*>& those) {
        for (const Button* one : those) row.button(one->id, one->words);
    };

    luardex::View view;
    // The time over the buttons, large where there is room for it.
    const bool large = room.height >= titleLine + gap + buttonLine;
    if (room.height < textLine + gap + buttonLine) {
        // One line: the time beside the buttons, as far as both fit.
        auto line = view.row();
        int left = room.width - buttons[0].width - gap;
        std::wstring words;
        for (const auto& form : {both, time})
            if (textWidth(form, 14) <= left) {
                words = form;
                break;
            }
        if (!words.empty()) {
            line.text(words, L"strong");
            left -= textWidth(words, 14);
        } else left = -gap;
        std::vector<const Button*> beside{&buttons[0]};
        // The others after the time, without taking its place.
        for (size_t index = 1; !words.empty() && index < 3 && left >= gap + buttons[index].width; ++index) {
            beside.push_back(&buttons[index]);
            left -= gap + buttons[index].width;
        }
        addButtons(line, beside);
        return view;
    }

    // What is used comes before what only tells: the other buttons, then the line, the heading and the count.
    int height = (large ? titleLine : textLine) + gap + buttonLine;
    bool full = false;
    const auto take = [&](int more) {
        full = full || height + gap + more > room.height;
        if (full) return false;
        height += gap + more;
        return true;
    };
    size_t rowsShown = 1;
    while (rowsShown < rows.size() && take(buttonLine)) ++rowsShown;
    const bool progress = take(bar);
    const bool head = take(headLine);
    const std::wstring finished = std::to_wstring(shown.finished) + L" 回";
    const std::wstring whole = L"終えた作業 " + finished;
    const bool count = take(labelLine);

    if (head) {
        auto top = view.row();
        const std::wstring state = shown.running ? L"実行中" : L"停止中";
        // Two gaps and the spacer between them leave the heading at least the width of a button.
        const bool badge = room.width >= 3 * gap + textWidth(state, 12) + 16 + buttonLine;
        top.text(phase, L"strong");
        if (badge) top.spacer().badge(state, shown.running ? L"accent" : L"neutral");
    }
    // Without the heading the time says which phase it is, in smaller figures where the large ones leave no room.
    if (head || textWidth(both, 14) > room.width) view.text(time, large ? L"title" : L"strong");
    else view.text(both, large && textWidth(both, 20) <= room.width ? L"title" : L"strong");
    if (progress) view.progress(share);
    for (size_t row = 0; row < rowsShown; ++row) {
        auto line = view.row();
        addButtons(line, rows[row]);
    }
    if (count) view.label(textWidth(whole, 12) <= room.width ? whole : L"作業 " + finished);
    return view;
}
}
