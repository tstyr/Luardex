#pragma once
// What the PC status widget shows in the room it has, apart from the program so that CTest can set the values
// and the room. With less room lines are left out and shortened, what warns last, and a larger widget never
// shows less than a smaller one.
#include "luardex_plugin.h"
#include "status.h"
#include <optional>
#include <string>
#include <vector>

namespace statusview {
// The heights of the host's parts in DIP, taken generously.
inline constexpr int labelLine = 18, headLine = 22, bar = 6, gap = 8, iconWide = 22;

// The width of one line in a font of this size, as generous as the widest face the settings offer.
inline int textWidth(std::wstring_view text, int size) {
    int hundredths = 0;
    for (const wchar_t c : text) hundredths += c >= 0x2000 ? 106 : c == L' ' || c == L':' ? 40 : c == L'%' ? 115 : 68;
    return (hundredths * size + 99) / 100;
}
inline int tailWidth(std::wstring_view text, bool badge) { return textWidth(text, 12) + (badge ? 16 : 0); }

// One heading with what it says: with its icon where all of it fits, without it, or in a few words alone, which
// name what they are about.
inline void heading(luardex::View& view, int width, int high, wchar_t glyph, const wchar_t* name,
    const std::wstring& says, const std::wstring& brief, bool warns) {
    // A text in a row keeps at least the width of a button; with less, the host cuts every part to an equal share.
    const int title = std::max(34, textWidth(name, 14));
    const int tail = says.empty() ? 0 : gap + tailWidth(says, warns);
    const auto add = [&](luardex::View& row, const std::wstring& words) {
        if (warns) row.badge(words, L"warning");
        else row.label(words);
    };
    if (high >= headLine && width >= iconWide + gap + title + gap + 8 + tail) {
        auto row = view.row();
        row.icon(glyph).text(name, L"strong").spacer();
        if (!says.empty()) add(row, says);
    } else if (says.empty()) {
        auto row = view.row();
        row.text(name, L"strong");
    } else if (high >= headLine && width >= title + tail) {
        auto row = view.row();
        row.text(name, L"strong");
        add(row, says);
    } else {
        // A badge is taller than the room of the lowest widgets.
        if (warns && high >= headLine) view.badge(tailWidth(says, true) <= width ? says : brief, L"warning");
        else view.label(warns && tailWidth(says, false) <= width ? says : brief);
    }
}

inline luardex::View draw(const std::optional<DriveSummary>& drives, const Power& power, const Network& network,
    luardex::Size room) {
    const size_t count = drives ? std::min<size_t>(drives->rows.size(), 2) : 0;
    const bool warns = drives && !drives->warning.empty();
    const bool low = powerLow(power);

    // What the heading of the drives says beside its name, and in few words.
    std::wstring says, brief;
    if (!drives) says = L"確認中", brief = L"ディスク確認中";
    else if (drives->rows.empty()) says = L"読み取れません", brief = L"ディスク不明";
    else if (warns) says = drives->warning, brief = drives->warning.substr(0, 2) + L" 残少";
    else if (drives->others) says = brief = L"ほか " + std::to_wstring(drives->others) + L" 台";

    // The lines in the order in which they are given room. The first is shown however low the widget is.
    bool header = false, supply = false, connection = false, texts[2]{}, bars[2]{};
    int height = -gap;
    bool full = false;
    const auto take = [&](bool& part, int high) {
        if (part) return;
        if (full || (height >= 0 && height + gap + high > room.height)) {
            full = true;
            return;
        }
        height += gap + high;
        part = true;
    };
    if (warns || !count) take(header, headLine);
    if (low) take(supply, headLine);
    if (count) take(texts[0], labelLine);
    take(supply, headLine);
    take(connection, headLine);
    take(header, headLine);
    if (count) take(bars[0], bar);
    if (count > 1) {
        take(texts[1], labelLine);
        take(bars[1], bar);
    }

    luardex::View view;
    if (header) heading(view, room.width, room.height, L'\uEDA2', L"ディスク", says, brief, warns);
    for (size_t index = 0; index < count; ++index) {
        if (!texts[index]) continue;
        const DriveRow& row = drives->rows[index];
        // "C: 空き 100 GB / 500 GB", then without the whole size, then without the word.
        const std::wstring free = row.text.substr(0, row.text.find(L" / "));
        const size_t word = free.find(L"空き ");
        const std::wstring bare = word == std::wstring::npos ? free : free.substr(0, word) + free.substr(word + 3);
        // Not as the bar's own label: the host adds the bar's percentage to that, and the share in use beside
        // the free space would read as the share that is free.
        view.label(textWidth(row.text, 12) <= room.width ? row.text :
            textWidth(free, 12) <= room.width ? free : bare);
        if (bars[index]) view.progress(row.used);
    }

    if (supply) {
        const std::wstring whole = powerText(power);
        const std::wstring charge = power.percent ? std::to_wstring(*power.percent) + L"%" : std::wstring();
        std::wstring few = power.source.empty() ? L"電源 確認中" : power.source == L"battery"
            ? (charge.empty() ? std::wstring(L"電池使用") : L"電池 " + charge)
            : !charge.empty() ? L"電源 " + charge : power.source == L"ac" ? L"電源接続" : L"電源不明";
        const int tail = gap + tailWidth(whole, low), title = std::max(34, textWidth(L"電源", 14));
        if (room.height >= headLine && room.width >= title + tail)
            heading(view, room.width, room.height, L'\uE945', L"電源", whole, few, low);
        else if (low && room.height >= headLine) view.badge(few, L"warning");
        else view.label(few);
    }
    if (connection) {
        const std::wstring whole = networkText(network);
        const auto& state = network.connectivity;
        const std::wstring few = state.empty() ? L"通信 確認中" : state == L"none" ? L"未接続" :
            state == L"local" ? L"ネットなし" : state == L"constrained" ? L"制限あり" :
            state != L"internet" ? L"通信 不明" : network.metered ? L"従量制接続" : L"接続済み";
        if (room.width >= textWidth(L"ネットワーク", 14) + gap + tailWidth(whole, false))
            heading(view, room.width, room.height, L'\uE774', L"ネットワーク", whole, few, false);
        // Alone, "checking" and "unknown" would not say what they are about.
        else view.label(!state.empty() && whole != L"不明" && tailWidth(whole, false) <= room.width ? whole : few);
    }
    return view;
}
}
