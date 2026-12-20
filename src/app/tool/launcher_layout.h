#pragma once

#include "core/common.h"

namespace dx::launcher {
enum class Filter { all, folders, favorites, recent };
enum class Order { name, recent, favorites };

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
    int reveal(size_t item, int scroll) const {
        const int top = static_cast<int>(item / columns) * rowHeight;
        const int bottom = top + rowHeight;
        if (top < scroll || height < rowHeight) return offset(top);
        return bottom > scroll + height ? offset(bottom - height) : offset(scroll);
    }
};

inline Layout measure(int width, int height, int targetWidth, int rowHeight, size_t count, bool list) {
    width = std::max(1, width);
    return {width, std::max(1, height), list ? 1 : std::clamp(width / std::max(1, targetWidth), 1, 12),
        std::max(1, rowHeight), count};
}
}
