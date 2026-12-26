#pragma once
// The last readings of the processor and memory, and what the widget and the panel show of them in the room they
// have. Nothing is read from Windows here.
#include "luardex_plugin.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace usageview {
// The heights of the host's parts in DIP, taken generously: what does not fit in a widget is cut off.
inline constexpr int titleLine = 29, gap = 8, bar = 6, barWithLabel = 26, caption = 20;
inline constexpr int chartLow = 24, chartHigh = 160, memoryChart = 48, largeFrom = 240;
inline constexpr size_t kept = 60; // Points of a chart.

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
    std::optional<double> cpu; // The last share that could be taken.
    double used{}, total{};    // Gigabytes; a total of 0: not read.
    History processor, memory;

    // What has just been measured. The first reading after a pause has no share: the last one stays in the
    // figure and is not counted again in the chart.
    void take(std::optional<double> share, double usedNow, double totalNow) {
        if (share) {
            cpu = share;
            processor.add(*share);
        }
        used = usedNow;
        total = totalNow;
        if (totalNow > 0) memory.add(usedNow / totalNow);
    }
};

inline std::wstring percent(double share) { return std::to_wstring(std::lround(share * 100)) + L"%"; }

// charts: the host draws them.
inline luardex::View draw(const Reading& reading, luardex::Size room, bool charts) {
    luardex::View view;
    const auto figure = reading.cpu ? percent(*reading.cpu) : std::wstring(L"計測中");
    if (room.height < titleLine) {
        view.text(L"CPU " + figure, L"strong");
        return view;
    }
    const bool icon = room.width >= 200;
    // Beside the figure, as much as there is room for.
    const int beside = room.width - (icon ? 22 + gap : 0) - gap - std::max(34, textWidth(figure, 20));
    const auto peak = percent(reading.processor.peak());
    std::vector<std::wstring> words;
    if (!reading.processor.values.empty()) words = {L"CPU・最大 " + peak};
    if (icon && !words.empty()) words.push_back(L"最大 " + peak);
    words.push_back(L"CPU");
    std::wstring said;
    for (const auto& word : words)
        if (textWidth(word, 12) <= beside) {
            said = word;
            break;
        }
    auto head = view.row();
    // Without the icon the words say whose figure it is. Where the highest fits only without the name beside
    // the large figure, a smaller figure with the name in it leaves room for both.
    const auto named = L"CPU " + figure;
    const auto most = L"最大 " + percent(reading.processor.peak());
    if (!icon && !reading.processor.values.empty() && said != words.front() &&
        textWidth(named, 14) + gap + textWidth(most, 12) <= room.width) {
        head.text(named, L"strong");
        head.label(most);
    } else if (!icon && said.empty()) head.text(named, L"strong");
    else {
        if (icon) head.icon(L'\uE950', {}, L"プロセッサ");
        head.text(figure, L"title");
        if (!said.empty()) head.label(said);
    }

    int rest = room.height - titleLine;
    const bool memory = reading.total > 0 && rest >= gap + barWithLabel;
    if (memory) rest -= gap + barWithLabel;
    const bool history = charts && memory && room.height >= largeFrom && reading.memory.values.size() >= 2 &&
        rest >= gap + caption + memoryChart + gap + chartLow;
    // What the processor's line leaves at its tallest goes to the line of the memory.
    int memoryHigh = memoryChart;
    if (history) {
        rest -= gap + caption + memoryChart;
        memoryHigh += std::clamp(rest - gap - chartHigh, 0, chartHigh - memoryChart);
        rest -= memoryHigh - memoryChart;
    }
    if (charts && reading.processor.values.size() >= 2 && rest >= gap + chartLow)
        view.chart(reading.processor.values, {}, {}, std::min(rest - gap, chartHigh));
    else if (rest >= gap + bar)
        view.progress(reading.cpu ? std::round(*reading.cpu * 100) / 100 : 0);
    if (memory) {
        const auto whole = L"メモリ " + std::to_wstring(std::lround(reading.used)) + L" / " +
            std::to_wstring(std::lround(reading.total)) + L" GB";
        // The share is written at the right end of the same line.
        const int left = room.width - gap - textWidth(L"100%", 12);
        view.progress(std::round(std::clamp(reading.used / reading.total, 0.0, 1.0) * 100) / 100,
            textWidth(whole, 12) <= left ? whole : L"メモリ");
        if (history) {
            const auto most = L"メモリ・最大 " + percent(reading.memory.peak());
            view.chart(reading.memory.values, textWidth(most, 12) <= left ? most : L"メモリ", {}, memoryHigh);
        }
    }
    return view;
}
}
