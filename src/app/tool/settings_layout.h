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
inline constexpr int width = 880, height = 660, minWidth = 640, minHeight = 480, screenMargin = 24;
inline constexpr int sidebar = 224, header = 92, margin = 24, contentWidest = 680;
// The sidebar is a panel of its own that floats at this distance from the edges of the window. Its end is the
// start of the page, less half the margin.
inline constexpr int panelInset = 8, panelWidth = 212;
inline constexpr int searchTop = 18, searchHeight = 32, fieldHeight = 28;
inline constexpr int navTop = 62, navRow = 34, navEdge = 16, navGroupGap = 10, navTile = 24, navGlyph = 17;
inline constexpr int close = 28;
inline constexpr int cardRadius = 16;                   // Of a group of rows.
// Of the preview a plugin brings. It is shown whole: the height only stops one made to be absurdly tall, which then
// says so, and keeps the control within what a window can be at any scale.
inline constexpr int sampleWidest = 360, sampleTallest = 4000;
inline constexpr int titleTile = 44, titleGlyph = 26;   // The sign of the page beside its title.
}

// What the window of the plugin store does not share with it: it has no sidebar and can be smaller.
namespace storeFrame {
inline constexpr int minWidth = 560, minHeight = 440;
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

// The tile behind the sign of a page, by the number of the page. Neighbours in the sidebar differ. The sign on
// it is white; the tile is a little lighter at its top (settingsTileTop).
struct SettingsTint { unsigned char red, green, blue; };
inline constexpr std::array<SettingsTint, 17> settingsTints{{
    {104, 112, 125}, {92, 88, 200}, {38, 112, 208}, {16, 126, 134}, {30, 122, 178}, {36, 134, 88}, {204, 62, 106},
    {204, 70, 58}, {38, 122, 200}, {26, 128, 104}, {92, 102, 122}, {184, 96, 20}, {40, 132, 72}, {78, 104, 148},
    {124, 86, 188}, {140, 80, 200}, {134, 98, 60}}};
inline constexpr double settingsTileTop = .14;          // How much white the top of the tile has.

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
    search,     // The same with the higher box of a search.
    pills,      // Choices or marks from the leading edge, in as many lines as they need.
    store,      // Something to get: its name, its tile, a caption, a mark, the text under them, and its buttons.
    hero,       // The same, larger and on a surface of its own.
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
    int listReach;                      // How far a list goes beyond the text of the rows: its plates have room there.
    int groupGap, titleGap, noteGap, cardGap, top, bottom;
    int gutter, galleryPad, galleryCard, galleryThree, cardsMin, cardsHeight;
    int search, badge;                  // The height of the box of a search, and of a mark.
    int tile, heroTile, heroPad;        // The tile of something to get, and the room inside the large one.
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

// The height of a plugin's preview, whose parts are `content` high with `pad` around them: never above `most`.
constexpr int settingsSampleHeight(int content, int pad, int most) {
    return content < most - 2 * pad ? content + 2 * pad : most;
}
// Whether that leaves some of the parts out.
constexpr bool settingsSampleCut(int content, int pad, int most) { return content > most - 2 * pad; }

// The column of the title and of the page: centred in the room between left and right, at most `widest`.
struct SettingsColumn { int left, width; };
SettingsColumn settingsColumn(int left, int right, int margin, int widest);

struct SettingsExtent { int width, height; };
// The window in pixels. saved is in DIPs and zero until the user has resized it; work is the free screen. least: in
// DIPs, unless the screen has less.
SettingsExtent settingsWindowSize(SettingsExtent saved, SettingsExtent work, const std::function<int(int)>& scale,
    SettingsExtent least = {settingsFrame::minWidth, settingsFrame::minHeight});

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
