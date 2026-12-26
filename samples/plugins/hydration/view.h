#pragma once
// What the water widget shows in the room it has, apart from the program so that CTest can set the count and
// the room. With less room parts are left out, the button that adds a glass last, and a larger widget never
// shows less than a smaller one.
#include "luardex_plugin.h"
#include <algorithm>
#include <string>

namespace waterview {
// The heights of the host's parts in DIP, taken generously.
inline constexpr int textLine = 21, headLine = 22, progressLine = 26, buttonLine = 34, sliderLine = 50, gap = 8;

// The width of one line in a font of this size, as generous as the widest face the settings offer.
inline int textWidth(std::wstring_view text, int size) {
    int hundredths = 0;
    for (const wchar_t c : text) hundredths += c >= 0x2000 ? 106 : c == L' ' ? 40 : c == L'%' ? 115 : 68;
    return (hundredths * size + 99) / 100;
}

inline luardex::View draw(int count, int goal, luardex::Size room) {
    const std::wstring number = std::to_wstring(count), most = std::to_wstring(goal);
    const std::wstring tally = number + L" / " + most + L" 杯";
    const double share = std::min(1.0, static_cast<double>(count) / goal);
    const auto buttonWide = [](std::wstring_view words) { return textWidth(words, 14) + 28; };
    const int less = buttonWide(L"戻す"), more = buttonWide(L"1 杯飲んだ"), brief = buttonWide(L"飲んだ");

    luardex::View view;
    const auto add = [&](luardex::View& row, const wchar_t* words) {
        row.button(L"plus", words, 0, count >= 99);
    };
    const auto back = [&](luardex::View& row) { row.button(L"minus", L"戻す", 0, count == 0); };

    if (room.height < textLine + gap + buttonLine) {
        // One line: the count beside the button that adds to it, as far as both fit.
        auto line = view.row();
        // With room for two digits, so that the tenth glass does not take the other button away.
        const int counted = textWidth(L"00 / " + most + L" 杯", 14) + gap;
        const bool told = counted + brief <= room.width;
        const bool longer = (told ? counted : 0) + more <= room.width;
        if (told) line.text(tally, L"strong");
        if (told && counted + (longer ? more : brief) + gap + less <= room.width) back(line);
        add(line, longer ? L"1 杯飲んだ" : L"飲んだ");
        return view;
    }

    // Both buttons side by side, with the shorter words if need be; otherwise the one that takes back has a row
    // of its own.
    const bool together = less + gap + brief <= room.width;
    const wchar_t* words = (together ? less + gap : 0) + more <= room.width ? L"1 杯飲んだ" : L"飲んだ";
    const bool bar = room.height >= progressLine + gap + buttonLine;

    // What is used comes before what only tells: the button that takes back, the goal, then the heading.
    int height = (bar ? progressLine : textLine) + gap + buttonLine;
    bool full = false;
    const auto take = [&](int part) {
        full = full || height + gap + part > room.height;
        if (full) return false;
        height += gap + part;
        return true;
    };
    const bool apart = !together && take(buttonLine);
    const bool slider = take(sliderLine);
    const bool head = take(headLine);

    if (head) {
        auto top = view.row();
        const bool reached = count >= goal;
        const int title = textWidth(L"水分補給", 14), badge = textWidth(L"達成", 12) + 16;
        // With the icon and the space that pushes the badge to the right, then without them.
        const bool wide = room.width >= 22 + gap + title + gap + 8 + (reached ? gap + badge : 0);
        if (wide) top.icon(L'\uEB42', {}, L"水");
        top.text(L"水分補給", L"strong");
        if (wide) top.spacer();
        if (reached && (wide || room.width >= title + gap + badge)) top.badge(L"達成", L"accent");
    }
    if (bar) {
        // The host writes the share at the right end of the caption.
        const bool fits = textWidth(tally, 12) + gap + textWidth(L"100%", 12) <= room.width;
        view.progress(share, fits ? tally : number + L"/" + most);
    } else view.text(tally, L"strong");
    auto line = view.row();
    if (together) back(line);
    add(line, words);
    if (apart) {
        auto second = view.row();
        back(second);
    }
    if (slider) view.slider(L"goal", L"目標（杯）", goal, 4, 16, 1);
    return view;
}
}
