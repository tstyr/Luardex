#pragma once
// The last readings of the GPU, and what the widget and the panel show of them in the room they have. Nothing is
// read from Windows here.
#include "luardex_plugin.h"
#include "engines.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace gpuview {
// The heights of the host's parts in DIP, taken generously: what does not fit in a widget is cut off.
inline constexpr int labelLine = 18, textLine = 21, titleLine = 29, gap = 8, bar = 6;
inline constexpr int chartLow = 24, chartHigh = 160;
inline constexpr size_t kept = 60; // Points of the chart.

// The width of one line in a font of this size, as generous as the widest face the settings offer. A Japanese
// character counts a little more than the size, for the fonts that round up at 125 and 175%.
inline int textWidth(std::wstring_view text, int size) {
    int hundredths = 0;
    for (const wchar_t c : text)
        hundredths += c >= 0x2000 ? 106 : c == L' ' || c == L':' || c == L'.' ? 40 :
            c == L'M' || c == L'W' || c == L'm' || c == L'%' ? 115 : 68;
    return (hundredths * size + 99) / 100;
}

// The last figures that were measured, the oldest first, from 0 to 1. A time in which nothing was measured, such
// as while nothing is shown, adds no point.
struct History {
    std::vector<double> values;
    void add(double value) {
        if (!std::isfinite(value)) return;
        values.push_back(std::round(std::clamp(value, 0.0, 1.0) * 100) / 100);
        if (values.size() > kept) values.erase(values.begin());
    }
    double peak() const { return values.empty() ? 0 : *std::max_element(values.begin(), values.end()); }
};

struct Reading {
    bool waiting = true, failed = false;
    GpuLoad load;
    double memory{}; // Bytes of dedicated video memory in use, on all adapters.
    History busiest;

    // What has just been read. Only a figure that was measured goes into the chart.
    void take(bool stillWaiting, bool couldNot, GpuLoad now, double bytes) {
        waiting = stillWaiting;
        failed = couldNot;
        load = std::move(now);
        memory = bytes;
        if (!waiting && !failed) busiest.add(load.busiest / 100);
    }
};

// Cut to what fits, not between the two halves of one character.
inline std::wstring fitted(std::wstring_view text, int size, int width) {
    if (textWidth(text, size) <= width) return std::wstring(text);
    for (size_t units = text.size(); units > 1; --units) {
        size_t end = units - 1;
        if (end && text[end - 1] >= 0xD800 && text[end - 1] <= 0xDBFF) --end;
        const auto shorter = std::wstring(text.substr(0, end)) + L"…";
        if (textWidth(shorter, size) <= width) return shorter;
    }
    return L"…";
}

// charts: the host draws them.
inline luardex::View draw(const Reading& reading, luardex::Size room, bool charts) {
    luardex::View view;
    const auto percent = [](double value) { return std::to_wstring(std::lround(value)) + L"%"; };
    if (reading.failed) {
        const std::wstring why = L"この PC では GPU の使用量を読み取れません";
        const int across = std::max(1, room.width - 14);
        const int lines = (textWidth(why, 12) + across - 1) / across;
        if (room.height >= textLine + gap + lines * labelLine) {
            view.text(L"GPU", L"strong");
            view.label(why);
        } else view.text(L"GPU 不明", L"strong");
        return view;
    }
    const auto figure = reading.waiting ? std::wstring(L"計測中") : percent(reading.load.busiest);
    if (room.height < titleLine) {
        view.text(L"GPU " + figure, L"strong");
        return view;
    }
    const bool icon = room.width >= 200;
    const int beside = room.width - (icon ? 22 + gap : 0) - gap - std::max(34, textWidth(figure, 20));
    std::vector<std::wstring> words;
    if (!reading.busiest.values.empty()) {
        const auto peak = percent(reading.busiest.peak() * 100);
        words = {L"GPU・最大 " + peak};
        if (icon) words.push_back(L"最大 " + peak);
    }
    words.push_back(L"GPU");
    std::wstring said;
    for (const auto& word : words)
        if (textWidth(word, 12) <= beside) {
            said = word;
            break;
        }
    auto head = view.row();
    // Without the icon the words say whose figure it is. Where the highest fits only without the name beside
    // the large figure, a smaller figure with the name in it leaves room for both.
    const auto named = L"GPU " + figure;
    const auto most = L"最大 " + percent(reading.busiest.peak() * 100);
    if (!icon && !reading.busiest.values.empty() && said != words.front() &&
        textWidth(named, 14) + gap + textWidth(most, 12) <= room.width) {
        head.text(named, L"strong");
        head.label(most);
    } else if (!icon && said.empty()) head.text(named, L"strong");
    else {
        if (icon) head.icon(L'\uE7F4', {}, L"画面");
        head.text(figure, L"title");
        if (!said.empty()) head.label(said);
    }
    if (reading.waiting) return view;

    int rest = room.height - titleLine;
    std::wstring memory;
    if (reading.memory > 0 && rest >= gap + labelLine) {
        const auto amount = std::to_wstring(std::lround(reading.memory / (1024.0 * 1024))) + L" MB";
        for (const auto& form : {L"専用メモリ " + amount, amount})
            if (textWidth(form, 12) <= room.width) {
                memory = form;
                rest -= gap + labelLine;
                break;
            }
    }
    // The three busiest kinds of engine, as far as there is room after the chart; further kinds only where the
    // chart is already as tall as every host draws it.
    constexpr int engine = gap + textLine;
    const int kinds = room.width >= 140 ? static_cast<int>(std::min<size_t>(reading.load.types.size(), 64)) : 0;
    const int engines = std::min(kinds, 3);
    int rows = 0;
    if (charts && reading.busiest.values.size() >= 2 && rest >= gap + chartLow) {
        rows = std::min(engines, (rest - gap - chartLow) / engine);
        const int high = std::min(rest - gap - rows * engine, chartHigh);
        if (rows == engines) rows = std::min(kinds, rows + (rest - gap - rows * engine - high) / engine);
        view.chart(reading.busiest.values, {}, {}, high);
    } else if (rest >= gap + bar) {
        rows = std::min(kinds, (rest - gap - bar) / engine);
        view.progress(std::clamp(std::round(reading.load.busiest), 0.0, 100.0) / 100);
    }
    for (int index = 0; index < rows; ++index) {
        const auto& [name, share] = reading.load.types[static_cast<size_t>(index)];
        const auto value = percent(share);
        auto line = view.row();
        // The names are the ones Windows gives.
        // A text takes the width left over, which puts the figure at the right.
        line.text(fitted(name.empty() ? std::wstring_view(L"その他") : std::wstring_view(name).substr(0, 32), 14,
            room.width - gap - textWidth(L"100 %", 14)));
        line.number(std::round(share), L"%");
    }
    if (!memory.empty()) view.label(memory);
    return view;
}
}
