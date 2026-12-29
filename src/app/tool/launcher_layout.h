#pragma once

#include "core/common.h"
#include <array>
#include <cmath>
#include <optional>

namespace dx::launcher {
enum class Filter { all, folders, favorites, recent };
enum class Order { name, recent, favorites, frequent };
// The words for the settings that offer a choice, in the order of their values.
inline constexpr std::array<const wchar_t*,4> orderNames{L"名前順", L"最近使用順", L"お気に入り順", L"使用頻度順"};
inline constexpr std::array<const wchar_t*,3> densityNames{L"詰める", L"標準", L"ゆったり"}, positionNames{L"上", L"中央", L"下"};
// The least width of a tile for each density, in DIP.
inline constexpr std::array<int,3> tileWidths{92, 104, 124};
// How the launcher is shown (Config::launcherStyle).
inline constexpr int styleScreen = 0, styleWindow = 1;
inline constexpr std::array<const wchar_t*,2> styleNames{L"全画面", L"ウィンドウ"};
// The sections of the list of apps; each has a heading that folds it.
enum SectionKind { sectionPinned, sectionFrequent, sectionRecent, sectionAll, sectionKinds };

// What surrounds the list: the search field with its actions, and the rows above the list. Sizes in DIP
// are turned into pixels at the given DPI.
inline constexpr int inset = 22, fieldHeight = 48, searchRowHeight = 44, searchRows = 8;
inline constexpr int searchStatusHeight = 27; // The line below the results that says what could not be searched.
struct Chrome {
    RECT back{}, field{}, icon{}, clear{}, options{}, mode{};
    int editLeft{}, editRight{};
    int captionTop{}, captionBottom{}; // Names the folder, filter or order; empty without one.
    int listTop{}, listBottom{};
};
inline Chrome measureChrome(int width, int height, int dpi, bool folder, bool caption, bool search = false, bool close = false) {
    const auto p = [dpi](int value) { return MulDiv(value, dpi, 96); };
    const int left = p(inset), right = std::max(left + 1, width - left);
    const int top = p(16), field = p(fieldHeight), action = p(36), compact = p(30), gap = p(5), glyph = p(19);
    const int actionTop = top + (field - action) / 2;
    Chrome c;
    c.back = {left, actionTop, left + action, actionTop + action};
    c.mode = {right - action, actionTop, right, actionTop + action};
    c.options = {c.mode.left - gap - action, actionTop, c.mode.left - gap, actionTop + action};
    const int fieldLeft = folder ? c.back.right + gap : left;
    c.field = {fieldLeft, top, std::max(fieldLeft + 1, search ? (close ? static_cast<int>(c.mode.left) - gap : right) : static_cast<int>(c.options.left) - p(8)), top + field};
    c.icon = {c.field.left + p(15), top + (field - glyph) / 2, c.field.left + p(15) + glyph, top + (field - glyph) / 2 + glyph};
    const int clearTop = top + (field - compact) / 2;
    c.clear = {c.field.right - p(6) - compact, clearTop, c.field.right - p(6), clearTop + compact};
    c.editLeft = c.icon.right + p(9);
    c.editRight = std::max(c.editLeft + 1, static_cast<int>(c.clear.left) - p(4));
    int next = c.field.bottom;
    if (caption) {
        c.captionTop = next + p(8);
        next = c.captionBottom = c.captionTop + p(20);
    }
    c.listTop = next + p(12);
    c.listBottom = std::max(c.listTop + p(18), height - p(14));
    return c;
}

// The scroll thumb within a track of the given length.
struct Thumb { int top{}, length{}; };

// A part of the list that starts on a row of its own, with a heading above it when header is not zero.
// Sections follow one another and together hold every item; a folded one holds none.
struct Section {
    size_t first{}, count{};
    int header{}, columns{}, rowHeight{};
};

struct Layout {
    int width{1}, height{1}, columns{1}, rowHeight{1};
    size_t count{};
    std::vector<Section> sections; // Empty for a list without headings.

    int columnsIn(const Section& section) const { return section.columns > 0 ? section.columns : columns; }
    int heightIn(const Section& section) const { return section.rowHeight > 0 ? section.rowHeight : rowHeight; }
    size_t rows(const Section& section) const {
        const int across = columnsIn(section);
        return (section.count + across - 1) / across;
    }
    int sectionHeight(const Section& section) const {
        return section.header + static_cast<int>(rows(section)) * heightIn(section);
    }
    int sectionTop(size_t index) const {
        int top = 0;
        for (size_t i = 0; i < index && i < sections.size(); ++i) top += sectionHeight(sections[i]);
        return top;
    }
    int totalHeight() const {
        if (!sections.empty()) return sectionTop(sections.size());
        return static_cast<int>((count + columns - 1) / columns) * rowHeight;
    }
    int maximum() const { return std::max(0, totalHeight() - height); }
    int offset(int value) const { return std::clamp(value, 0, maximum()); }
    // The first item of the first row in view, and one past the last item of the last one.
    size_t first(int scroll) const {
        if (sections.empty()) return static_cast<size_t>(offset(scroll) / rowHeight) * columns;
        const int from = offset(scroll);
        int top = 0;
        for (const auto& section : sections) {
            const int items = top + section.header;
            top += sectionHeight(section);
            if (!section.count || top <= from) continue;
            return section.first + static_cast<size_t>(std::max(0, from - items) / heightIn(section)) * columnsIn(section);
        }
        return count;
    }
    size_t last(int scroll) const {
        if (sections.empty()) {
            const auto endRow = (offset(scroll) + height + rowHeight - 1) / rowHeight;
            return std::min(count, static_cast<size_t>(endRow) * columns);
        }
        const int to = offset(scroll) + height;
        size_t end = first(scroll);
        int top = 0;
        for (const auto& section : sections) {
            const int items = top + section.header;
            top += sectionHeight(section);
            if (!section.count || items >= to) continue;
            const int step = heightIn(section);
            const auto visible = static_cast<size_t>((to - items + step - 1) / step) * columnsIn(section);
            end = std::max(end, section.first + std::min(section.count, visible));
        }
        return end;
    }
    size_t poolSize() const {
        auto pool = static_cast<size_t>(height / rowHeight + 2) * columns;
        for (const auto& section : sections) {
            if (!section.columns && !section.rowHeight) continue;
            // The regular pool already covers regular rows on either side of this section.
            pool += std::min(section.count, static_cast<size_t>(height / heightIn(section) + 2) * columnsIn(section));
        }
        return std::min(pool, count);
    }

    // The section that holds an item.
    size_t sectionOf(size_t item) const {
        for (size_t i = 0; i < sections.size(); ++i)
            if (item >= sections[i].first && item < sections[i].first + sections[i].count) return i;
        return sections.size();
    }
    // Where the row of an item starts, and where it starts together with the heading above it.
    int rowTop(size_t item) const {
        const auto index = sectionOf(item);
        if (index == sections.size()) return static_cast<int>(item / columns) * rowHeight;
        const auto& section = sections[index];
        return sectionTop(index) + section.header + static_cast<int>((item - section.first) / columnsIn(section)) * heightIn(section);
    }
    int rowTopWithHeading(size_t item) const {
        const auto index = sectionOf(item);
        const int top = rowTop(item);
        return index < sections.size() && item - sections[index].first < static_cast<size_t>(columnsIn(sections[index]))
            ? top - sections[index].header : top;
    }
    // The item a row up or down in the same column, across headings. None past the first or the last row.
    std::optional<size_t> step(size_t item, bool down) const {
        const auto index = sectionOf(item);
        const size_t first = index < sections.size() ? sections[index].first : 0;
        const size_t end = index < sections.size() ? first + sections[index].count : count;
        const int across = index < sections.size() ? columnsIn(sections[index]) : columns;
        const size_t column = (item - first) % across;
        if (down) {
            const size_t next = item - column + across;
            if (next < end) return std::min(end - 1, next + column);
            for (size_t i = index + 1; i < sections.size(); ++i)
                if (sections[i].count) return sections[i].first + std::min({sections[i].count - 1, static_cast<size_t>(columnsIn(sections[i]) - 1), column});
            return std::nullopt;
        }
        if (item - first >= static_cast<size_t>(across)) return item - across;
        for (size_t i = std::min(index, sections.size()); i-- > 0;) {
            if (!sections[i].count) continue;
            const auto previousColumns = static_cast<size_t>(columnsIn(sections[i]));
            const auto lastRow = (sections[i].count - 1) / previousColumns * previousColumns;
            return sections[i].first + lastRow + std::min({sections[i].count - lastRow - 1, previousColumns - 1, column});
        }
        return std::nullopt;
    }

    Thumb thumb(int track, int minimum, int scroll) const {
        if (maximum() == 0 || track <= 0) return {0, std::max(0, track)};
        const int length = std::min(track, std::max(minimum, MulDiv(track, height, totalHeight())));
        return {MulDiv(offset(scroll), track - length, maximum()), length};
    }
    // The scroll offset that puts the top of the thumb at the given place.
    int offsetAt(int thumbTop, int track, int minimum) const {
        const int travel = track - thumb(track, minimum, 0).length;
        return travel > 0 ? MulDiv(std::clamp(thumbTop, 0, travel), maximum(), travel) : 0;
    }

    RECT bounds(size_t item, int scroll) const {
        const auto index = sectionOf(item);
        const size_t first = index < sections.size() ? sections[index].first : 0;
        const int across = index < sections.size() ? columnsIn(sections[index]) : columns;
        const int step = index < sections.size() ? heightIn(sections[index]) : rowHeight;
        const int column = static_cast<int>((item - first) % across);
        const int top = rowTop(item) - offset(scroll);
        return {width * column / across, top, width * (column + 1) / across, top + step};
    }
    // The offset that puts a row at the top, so many rows from the one nearest to the given offset. The end
    // of the list and a dragged thumb leave a part of a row there; counting from the nearest row keeps the
    // next step close to a whole one.
    int rowStop(int scroll, int by) const {
        if (sections.empty()) return offset(((offset(scroll) + rowHeight / 2) / rowHeight + by) * rowHeight);
        // Each row is a place to stop; the first row of a section stops with its heading in view.
        std::vector<int> stops;
        int top = 0;
        for (const auto& section : sections) {
            stops.push_back(top);
            for (size_t row = 1; row < rows(section); ++row)
                stops.push_back(top + section.header + static_cast<int>(row) * heightIn(section));
            top += sectionHeight(section);
        }
        const int from = offset(scroll);
        size_t nearest = 0;
        for (size_t i = 1; i < stops.size(); ++i)
            if (std::abs(stops[i] - from) <= std::abs(stops[nearest] - from)) nearest = i;
        const auto target = std::clamp<long long>(static_cast<long long>(nearest) + by, 0,
            static_cast<long long>(stops.size()) - 1);
        return offset(stops[static_cast<size_t>(target)]);
    }
    int reveal(size_t item, int scroll) const {
        const auto box = bounds(item, 0);
        const int top = box.top, bottom = box.bottom, heading = rowTopWithHeading(item);
        if (height < box.bottom - box.top) return offset(top);
        // The heading comes along when it fits.
        if (heading < scroll) return offset(bottom - heading <= height ? heading : top);
        return bottom > scroll + height ? offset(bottom - height) : offset(scroll);
    }
};

// Moves the list like a critically damped spring. The target can change on the way without a jump in speed,
// so that successive notches of the wheel run into one movement.
struct ScrollMotion {
    static constexpr double rate = .034; // Per millisecond: a row takes about 0.2 seconds.
    double position{}, velocity{};
    bool active{};

    void start(int from) {
        if (active) return;
        position = from;
        velocity = 0;
        active = true;
    }
    int advance(int target, double elapsedMs) {
        const double time = std::max(0.0, elapsedMs), left = std::exp(-rate * time);
        const double distance = position - target, pull = (velocity + rate * distance) * time;
        position = target + (distance + pull) * left;
        velocity = (velocity - rate * pull) * left;
        if (std::abs(position - target) < .5 && std::abs(velocity) < .02) *this = {static_cast<double>(target)};
        return static_cast<int>(std::lround(position));
    }
};

inline Layout measure(int width, int height, int targetWidth, int rowHeight, size_t count, bool list) {
    width = std::max(1, width);
    return {width, std::max(1, height), list ? 1 : std::clamp(width / std::max(1, targetWidth), 1, 12),
        std::max(1, rowHeight), count, {}};
}
}
