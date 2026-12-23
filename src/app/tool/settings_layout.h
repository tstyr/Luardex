#pragma once

#include "graphics/motion.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <functional>
#include <vector>

namespace dx::ui {

// The frame of the settings window, in DIPs. The grid of a page is SettingsGrid.
namespace settingsFrame {
inline constexpr int width = 860, height = 640, minWidth = 640, minHeight = 480, screenMargin = 24;
inline constexpr int sidebar = 220, header = 86, margin = 24, contentWidest = 680;
inline constexpr int searchTop = 16, searchHeight = 32, fieldHeight = 28;
inline constexpr int navTop = 56, navRow = 32, navEdge = 10, navGroupGap = 12, navTile = 22, navGlyph = 14;
inline constexpr int close = 28;
}

// The sidebar lists the pages by meaning, in groups. The numbers are the pages; they never change with the order.
struct SettingsNavEntry { int page, group; };
inline constexpr std::array<SettingsNavEntry, 17> settingsNavOrder{{
    {0, 0}, {1, 0},
    {2, 1}, {3, 1}, {15, 1}, {4, 1}, {5, 1},
    {6, 2}, {7, 2}, {8, 2}, {9, 2},
    {10, 3}, {11, 3}, {12, 3}, {14, 3}, {13, 3}, {16, 3},
}};
struct SettingsNavPlace { int page, group, top; };
// Where each of the first `pages` pages is listed, from `top` down, in the order of the sidebar.
std::vector<SettingsNavPlace> settingsNavPlaces(int pages, int top, int row, int groupGap);

// The tile behind the sign of a page: one calm colour for each group. The sign on it is white.
struct SettingsTint { unsigned char red, green, blue; };
inline constexpr std::array<SettingsTint, 4> settingsTints{{{104, 112, 125}, {35, 122, 99}, {63, 108, 166}, {118, 100, 160}}};
int settingsNavGroup(int page);

// What a row of a settings page is made of, in the order of its controls.
enum class SettingsColumns {
    single,     // One control over the whole row, as high as the row asks: a list.
    title,      // The name of a group, above its card.
    footnote,   // An explanation below a card.
    text,       // Words inside a card; a second control is a quieter line under the first.
    command,    // A name and a button as wide as its text.
    choice,     // A name and a field that opens a list or takes typed text.
    toggle,     // A name and a switch; a third control is a quieter line under the name.
    value,      // A name and what it stands at.
    slider,     // A name, a slider and its value.
    segmented,  // The choices of one value side by side in one track.
    buttons,    // Buttons at the trailing edge.
    named,      // A name and buttons.
    field,      // A text box that takes the width, and its buttons.
    stacked,    // A name over a control of the full width.
    gallery,    // Pictures, two or three in a line.
    cards,      // Large samples outside a card.
    gap         // Between two cards of one group.
};

inline constexpr int segmentSlideMs = motion::change;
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

// The sizes of a page, all already scaled to pixels.
struct SettingsGrid {
    int row, control;                   // The least height of a row and the height of what is in it.
    int padX, padY, gap, buttonGap;     // Inside a card; between a name and its control; between buttons.
    int lineGap;                        // Between a name and the line under it.
    int labelMin, labelMax, sliderMin, sliderValue;
    int toggle, toggleRing;             // The width of the switch's window, and the room around the switch in it.
    int groupGap, titleGap, noteGap, cardGap, top, bottom;
    int gutter, galleryPad, galleryCard, galleryThree, cardsMin, cardsHeight;
};
// scale turns DIPs into pixels.
SettingsGrid settingsGrid(const std::function<int(int)>& scale);

struct SettingsCell {
    int x, y, width, height;
};

struct SettingsRowInput {
    SettingsColumns kind;
    int height{};               // The least height asked for, in pixels; 0 for the usual one.
    std::vector<int> wants;     // For each control, how wide it would like to be.
};
struct SettingsRowPlan {
    int height{};
    std::vector<SettingsCell> cells; // One for each control, from the left top of the row.
};
// How high the text of a control is when it is wrapped at that width.
using SettingsTextHeight = std::function<int(std::size_t control, int width)>;
// width: of the card.
SettingsRowPlan planSettingsRow(const SettingsRowInput& row, int width, const SettingsGrid& grid,
    const SettingsTextHeight& textHeight);

struct SettingsStackRow { SettingsColumns kind; bool grouped; int height; };
struct SettingsSpan { int from, to; };
struct SettingsStack {
    std::vector<int> tops;              // Of each row.
    std::vector<SettingsSpan> cards;    // From the top to the bottom of each card.
    std::vector<int> rules;             // Where a line divides two rows of a card.
    int extent{};
};
SettingsStack stackSettingsRows(const std::vector<SettingsStackRow>& rows, const SettingsGrid& grid);

// The column of the title and of the page: centred in the room between left and right, at most `widest`.
struct SettingsColumn { int left, width; };
SettingsColumn settingsColumn(int left, int right, int margin, int widest);

struct SettingsExtent { int width, height; };
// The window in pixels. saved is in DIPs and zero until the user has resized it; work is the free screen.
SettingsExtent settingsWindowSize(SettingsExtent saved, SettingsExtent work, const std::function<int(int)>& scale);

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

}
