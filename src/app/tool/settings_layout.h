#pragma once

namespace dx::ui {

// segmented: the choices of one value, side by side in one track.
enum class SettingsColumns { single, equal, action, slider, gallery, segmented };
inline constexpr int segmentSlideMs = 160;
// Where the selection is, in segments, while it slides from one choice to another.
inline double segmentPosition(double from, int to, unsigned long long elapsed) {
    const double left = 1.0 - (elapsed >= segmentSlideMs ? 1.0 : static_cast<double>(elapsed) / segmentSlideMs);
    return to - (to - from) * left * left * left;
}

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
    SettingsCell bounds{};
    bool above{};
};

// The viewport and anchor share a coordinate space. Leave room for whole list rows.
SettingsChoicePlacement placeSettingChoices(SettingsCell viewport,SettingsCell anchor,
    int itemCount,int rowHeight,int padding,int gap);

// All dimensions are already scaled to pixels. Cells are relative to the row origin.
SettingsRowLayout measureSettingsRow(SettingsColumns kind, int count, bool grouped,
    int width, int rowHeight, const SettingsRowMetrics& metrics);
SettingsCell settingsCell(const SettingsRowLayout& row, int index, bool isEdit,
    const SettingsRowMetrics& metrics);

}
