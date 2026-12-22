#pragma once

#include <chrono>

namespace dx::ui {

// segmented: the choices of one value, side by side in one track.
// wideAction: an action row whose field holds longer names and gets more of a narrow row.
enum class SettingsColumns { single, equal, action, wideAction, slider, gallery, segmented };
inline constexpr int segmentSlideMs = 160;
// Where the selection is, in segments, while it slides from one choice to another.
inline double segmentPosition(double from, int to, unsigned long long elapsed) {
    const double left = 1.0 - (elapsed >= segmentSlideMs ? 1.0 : static_cast<double>(elapsed) / segmentSlideMs);
    return to - (to - from) * left * left * left;
}

struct SettingsScrollMotion {
    using Clock = std::chrono::steady_clock;
    static constexpr auto duration = std::chrono::milliseconds{160};

    int from{}, target{};
    Clock::time_point started{};

    bool active() const { return from != target; }
    void push(int current, int movement, int limit, Clock::time_point now);
    int advance(Clock::time_point now);
};

struct SettingsRowMetrics {
    int equalColumnWidth;   // minimum column width of a grouped equal row
    int materialCardWidth;  // minimum column width of an ungrouped equal row
    int galleryThreeColumnWidth;
    int gutter;
    int cardPadding;
    int rowPadding;
    int topInset;
    int verticalPadding;
    int actionMinWidth;
    int actionMaxWidth;
    int sliderValueWidth;
    int editHeight;
};

struct SettingsRowLayout {
    SettingsColumns kind;
    int width;
    int rowHeight;
    int columns;
    int lines;
    bool grouped;

    int height() const { return rowHeight * lines; }
};

struct SettingsCell {
    int x, y, width, height;
};

struct SettingsChoicePlacement {
    SettingsCell offset{};
    bool above{};

    SettingsCell boundsAt(SettingsCell anchor) const {
        return {anchor.x+offset.x,anchor.y+offset.y,offset.width,offset.height};
    }
};

// Choose a side and offset when opening. Keep that offset as the anchor moves.
SettingsChoicePlacement placeSettingChoices(SettingsCell viewport,SettingsCell anchor,
    int itemCount,int rowHeight,int padding,int gap);

// All dimensions are already scaled to pixels. Cells are relative to the row origin.
SettingsRowLayout measureSettingsRow(SettingsColumns kind, int count, bool grouped,
    int width, int rowHeight, const SettingsRowMetrics& metrics);
SettingsCell settingsCell(const SettingsRowLayout& row, int index, bool isEdit,
    const SettingsRowMetrics& metrics);

}
