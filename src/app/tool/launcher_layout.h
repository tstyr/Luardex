#pragma once

#include "core/common.h"
#include <cmath>

namespace dx::launcher {
enum class Filter { all, folders, favorites, recent };
enum class Order { name, recent, favorites };

// What surrounds the list: the search field with its actions, and the rows above the list. Sizes in DIP
// are turned into pixels at the given DPI.
inline constexpr int inset = 20;
struct Chrome {
    RECT back{}, field{}, icon{}, clear{}, options{}, mode{};
    int editLeft{}, editRight{};
    int captionTop{}, captionBottom{}; // Names the folder, filter or order; empty without one.
    int recentHeadingTop{}, recentTop{}, recentBottom{}; // Empty without recent apps.
    int listTop{}, listBottom{};
};
inline Chrome measureChrome(int width, int height, int dpi, bool folder, bool caption, bool recent) {
    const auto p = [dpi](int value) { return MulDiv(value, dpi, 96); };
    const int left = p(inset), right = std::max(left + 1, width - left);
    const int top = p(16), field = p(40), action = p(36), compact = p(28), gap = p(4), glyph = p(16);
    const int actionTop = top + (field - action) / 2;
    Chrome c;
    c.back = {left, actionTop, left + action, actionTop + action};
    c.mode = {right - action, actionTop, right, actionTop + action};
    c.options = {c.mode.left - gap - action, actionTop, c.mode.left - gap, actionTop + action};
    const int fieldLeft = folder ? c.back.right + gap : left;
    c.field = {fieldLeft, top, std::max(fieldLeft + p(90), static_cast<int>(c.options.left) - p(8)), top + field};
    c.icon = {c.field.left + p(13), top + (field - glyph) / 2, c.field.left + p(13) + glyph, top + (field - glyph) / 2 + glyph};
    const int clearTop = top + (field - compact) / 2;
    c.clear = {c.field.right - p(6) - compact, clearTop, c.field.right - p(6), clearTop + compact};
    c.editLeft = c.icon.right + p(9);
    c.editRight = std::max(c.editLeft + 1, static_cast<int>(c.clear.left) - p(4));
    int next = c.field.bottom;
    if (caption) {
        c.captionTop = next + p(8);
        next = c.captionBottom = c.captionTop + p(20);
    }
    if (recent) {
        c.recentHeadingTop = next + p(10);
        c.recentTop = c.recentHeadingTop + p(22);
        next = c.recentBottom = c.recentTop + p(34);
    }
    c.listTop = next + p(12);
    c.listBottom = std::max(c.listTop + p(18), height - p(10));
    return c;
}

// The scroll thumb within a track of the given length.
struct Thumb { int top{}, length{}; };

struct Layout {
    int width{1}, height{1}, columns{1}, rowHeight{1};
    size_t count{};

    int totalHeight() const {
        return static_cast<int>((count + columns - 1) / columns) * rowHeight;
    }
    int maximum() const { return std::max(0, totalHeight() - height); }
    int offset(int value) const { return std::clamp(value, 0, maximum()); }
    size_t first(int scroll) const { return static_cast<size_t>(offset(scroll) / rowHeight) * columns; }
    size_t last(int scroll) const {
        const auto endRow = (offset(scroll) + height + rowHeight - 1) / rowHeight;
        return std::min(count, static_cast<size_t>(endRow) * columns);
    }
    size_t poolSize() const { return static_cast<size_t>(height / rowHeight + 2) * columns; }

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
        const int column = static_cast<int>(item % columns);
        const int top = static_cast<int>(item / columns) * rowHeight - offset(scroll);
        return {width * column / columns, top, width * (column + 1) / columns, top + rowHeight};
    }
    // The offset that puts a row at the top, so many rows from the one nearest to the given offset. The end
    // of the list and a dragged thumb leave a part of a row there; counting from the nearest row keeps the
    // next step close to a whole one.
    int rowStop(int scroll, int rows) const {
        return offset(((offset(scroll) + rowHeight / 2) / rowHeight + rows) * rowHeight);
    }
    int reveal(size_t item, int scroll) const {
        const int top = static_cast<int>(item / columns) * rowHeight;
        const int bottom = top + rowHeight;
        if (top < scroll || height < rowHeight) return offset(top);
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
        std::max(1, rowHeight), count};
}
}
