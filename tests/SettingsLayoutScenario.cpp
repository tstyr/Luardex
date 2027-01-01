#include "app/tool/settings_layout.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
using namespace dx::ui;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

void cellIs(SettingsCell cell, int x, int y, int width, int height, const char* message) {
    require(cell.x == x && cell.y == y && cell.width == width && cell.height == height, message);
}

// The same rounding as App::p() at a scale in percent.
std::function<int(int)> scaled(int percent) {
    return [percent](int value) { return (value * percent + 50) / 100; };
}

// Text that is as wide as `natural` pixels takes as many lines as it needs.
SettingsRowPlan plan(SettingsColumns kind, int width, const SettingsGrid& grid, std::vector<int> wants,
    int line, int height = 0) {
    const auto natural = wants;
    return planSettingsRow({kind, height, std::move(wants)}, width, grid, [&](std::size_t at, int room) {
        return line * std::max(1, (natural[at] + room - 1) / std::max(1, room));
    });
}

bool overlap(const SettingsCell& a, const SettingsCell& b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

double luminance(SettingsTint colour) {
    const auto linear = [](int channel) {
        const double value = channel / 255.0;
        return value <= .04045 ? value / 12.92 : std::pow((value + .055) / 1.055, 2.4);
    };
    return .2126 * linear(colour.red) + .7152 * linear(colour.green) + .0722 * linear(colour.blue);
}

void sidebar() {
    // The order of the sidebar lists every page once: it only says where a page is shown.
    std::array<int, settingsNavOrder.size()> seen{};
    for (const auto& entry : settingsNavOrder) {
        require(entry.page >= 0 && entry.page < static_cast<int>(seen.size()), "a sidebar entry names a page");
        ++seen[static_cast<std::size_t>(entry.page)];
        require(entry.group >= 0 && entry.group < 4, "every page is in one of the four groups");
    }
    static_assert(settingsTints.size() == settingsNavOrder.size(), "every page has a colour");
    for (std::size_t i = 1; i < settingsNavOrder.size(); ++i) {
        const auto& above = settingsTints[static_cast<std::size_t>(settingsNavOrder[i - 1].page)];
        const auto& below = settingsTints[static_cast<std::size_t>(settingsNavOrder[i].page)];
        const int apart = std::abs(above.red - below.red) + std::abs(above.green - below.green) + std::abs(above.blue - below.blue);
        require(apart >= 40, "neighbours in the sidebar have colours of their own");
    }
    for (const int times : seen) require(times == 1, "every page is listed exactly once");
    const std::array<int, 17> order{0, 1, 2, 3, 15, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 13, 16};
    for (const int pages : {16, 17}) {
        const auto places = settingsNavPlaces(pages, 2, 32, 12);
        require(places.size() == static_cast<std::size_t>(pages), "the debug page is listed only when there is one");
        for (std::size_t i = 0; i < places.size(); ++i) {
            require(places[i].page == order[i], "the sidebar order");
            if (!i) continue;
            const int step = places[i].top - places[i - 1].top;
            require(step == (places[i].group == places[i - 1].group ? 32 : 44), "rows touch; groups stand apart");
        }
    }
    const auto lighter = [](unsigned char channel) {
        return static_cast<unsigned char>(std::lround(channel + (255 - channel) * settingsTileTop));
    };
    for (const auto& tint : settingsTints)
        for (const auto& part : {tint, SettingsTint{lighter(tint.red), lighter(tint.green), lighter(tint.blue)}})
            require(1.05 / (luminance(part) + .05) >= 3.0, "a white sign keeps 3:1 on its tile, also at its lighter top");
}

void window() {
    const auto one = scaled(100), two = scaled(200);
    auto size = settingsWindowSize({}, {1920, 1040}, one);
    require(size.width == 880 && size.height == 660, "the usual size");
    size = settingsWindowSize({900, 700}, {1920, 1040}, one);
    require(size.width == 900 && size.height == 700, "a size chosen by the user is kept");
    size = settingsWindowSize({300, 200}, {1920, 1040}, one);
    require(size.width == 640 && size.height == 480, "not below the least size");
    size = settingsWindowSize({2400, 1400}, {1920, 1040}, one);
    require(size.width == 1896 && size.height == 1016, "not beyond the screen");
    // 200 % on 1366x768: the least height is more than there is.
    size = settingsWindowSize({}, {1366, 728}, two);
    require(size.width == 1318 && size.height == 728, "a small screen gets all it has");
    size = settingsWindowSize({}, {500, 300}, one);
    require(size.width == 500 && size.height == 300, "never larger than the work area");
    // The store has no sidebar, so it can be made smaller; the rest is the same.
    const SettingsExtent store{storeFrame::minWidth, storeFrame::minHeight};
    size = settingsWindowSize({}, {1920, 1040}, one, store);
    require(size.width == 880 && size.height == 660, "the usual size of the store");
    size = settingsWindowSize({300, 200}, {1920, 1040}, one, store);
    require(size.width == 560 && size.height == 440, "not below the least size of the store");

    auto column = settingsColumn(220, 860, 24, 680);
    require(column.left == 244 && column.width == 592, "the page fills a narrow window between its margins");
    column = settingsColumn(220, 1200, 24, 680);
    require(column.left == 370 && column.width == 680, "a wide window centres the page");
}

// Every row at every width the window can have, at the scales of Windows.
void grids() {
    for (const int percent : {100, 125, 150, 175, 200}) {
        const auto p = scaled(percent);
        const auto grid = settingsGrid(p);
        const int line = p(20), edge = grid.padX;
        const int least = settingsFrame::minWidth - settingsFrame::sidebar - 2 * settingsFrame::margin;
        for (int dip = least; dip <= 1200 - settingsFrame::sidebar - 2 * settingsFrame::margin; dip += 7) {
            const int width = p(std::min(dip, settingsFrame::contentWidest));
            struct Case { SettingsColumns kind; std::vector<int> wants; std::size_t first; };
            const std::vector<Case> cases{
                {SettingsColumns::command, {p(150), p(120)}, 1},
                {SettingsColumns::command, {p(520), p(150)}, 1},
                {SettingsColumns::choice, {p(150), p(188)}, 1},
                {SettingsColumns::choice, {p(330), p(200)}, 1},
                {SettingsColumns::toggle, {p(180), p(90)}, 1},
                {SettingsColumns::toggle, {p(700), p(90), p(640)}, 1},
                {SettingsColumns::value, {p(120), p(190)}, 2},
                {SettingsColumns::value, {p(200), p(600)}, 2},
                {SettingsColumns::slider, {p(130), p(100), p(60)}, 1},
                {SettingsColumns::segmented, {p(80), p(64), p(64), p(80)}, 1},
                {SettingsColumns::segmented, {p(80), p(150), p(150)}, 1},
                {SettingsColumns::segmented, {p(200), p(100), p(100), p(100), p(100)}, 1},
                {SettingsColumns::buttons, {p(90), p(90)}, 0},
                {SettingsColumns::buttons, {p(180), p(180), p(180), p(180)}, 0},
                {SettingsColumns::named, {p(140), p(80), p(64)}, 1},
                {SettingsColumns::named, {p(400), p(200), p(200)}, 1},
                {SettingsColumns::field, {p(200), p(110)}, 0},
                {SettingsColumns::field, {p(200), p(300), p(120)}, 0},
                {SettingsColumns::stacked, {p(700), p(200)}, 1},
                {SettingsColumns::single, {p(200)}, 0},
                {SettingsColumns::gallery, {1, 1, 1, 1, 1}, 0},
                {SettingsColumns::cards, {1, 1}, 0},
                {SettingsColumns::text, {p(800), p(900)}, 2},
            };
            for (const auto& each : cases) {
                const auto row = plan(each.kind, width, grid, each.wants, line,
                    each.kind == SettingsColumns::single ? p(180) : 0);
                const auto where = "row " + std::to_string(static_cast<int>(each.kind)) + " at " +
                    std::to_string(percent) + "% width " + std::to_string(dip);
                const auto check = [&](bool condition, const char* message) {
                    require(condition, (std::string(message) + ": " + where).c_str());
                };
                if (each.kind != SettingsColumns::cards) check(row.height >= grid.row, "a row is at least 48 high");
                for (std::size_t i = 0; i < row.cells.size(); ++i) {
                    const auto& cell = row.cells[i];
                    check(cell.x >= 0 && cell.y >= 0 && cell.width > 0 && cell.x + cell.width <= width &&
                        cell.y + cell.height <= row.height, "a control stays in its row");
                    // The value of a slider and the line under a switch are only read.
                    const bool read = i > 1 && (each.kind == SettingsColumns::slider || each.kind == SettingsColumns::toggle);
                    if (i >= each.first && !read) check(cell.height >= p(28), "what is pressed is at least 28 high");
                    for (std::size_t j = 0; j < i; ++j) check(!overlap(cell, row.cells[j]), "controls do not overlap");
                }
                // One trailing edge for everything a row ends with. The switch keeps a ring of room for its focus,
                // and a choice stands inside a field that is as much larger.
                const auto& last = row.cells.back();
                const bool ring = each.kind == SettingsColumns::toggle || each.kind == SettingsColumns::choice;
                const int end = ring ? width - edge + grid.toggleRing : width - edge;
                switch (each.kind) {
                case SettingsColumns::command: case SettingsColumns::choice: case SettingsColumns::slider:
                case SettingsColumns::segmented: case SettingsColumns::stacked:
                    check(last.x + last.width == end, "the trailing edge");
                    break;
                case SettingsColumns::toggle: case SettingsColumns::value:
                    check(row.cells[1].x + row.cells[1].width == end, "the trailing edge");
                    break;
                case SettingsColumns::buttons: case SettingsColumns::named: case SettingsColumns::field:
                    check(last.x + last.width == end, "the trailing edge");
                    break;
                case SettingsColumns::single:
                    check(last.x + last.width == end + grid.listReach && last.x == edge - grid.listReach && last.x > 0,
                        "a list reaches as far beyond the text on both sides, inside the card");
                    break;
                default: break;
                }
            }
        }
    }
}

void rows() {
    const auto grid = settingsGrid(scaled(100));
    auto row = plan(SettingsColumns::gallery, 419, grid, {1, 1, 1, 1, 1}, 20);
    require(row.height == 3 * 104 + 2 * 8 + 32, "a narrow gallery wraps to two columns");
    cellIs(row.cells[4], 17, 240, 189, 104, "last narrow gallery cell");
    row = plan(SettingsColumns::gallery, 420, grid, {1, 1, 1, 1, 1}, 20);
    require(row.height == 2 * 104 + 8 + 32, "the threshold allows three columns");
    cellIs(row.cells[4], 148, 128, 124, 104, "last wide gallery cell");

    row = plan(SettingsColumns::cards, 300, grid, {1, 1}, 20);
    require(row.height == 208 && row.cells[1].y == 108 && row.cells[0].width == 300,
        "material cards stack when they are narrow");
    row = plan(SettingsColumns::cards, 400, grid, {1, 1}, 20);
    cellIs(row.cells[1], 204, 0, 196, 100, "second material card beside the first");

    row = plan(SettingsColumns::command, 592, grid, {150, 96}, 20);
    require(row.height == 48, "a button and its margins");
    cellIs(row.cells[0], 16, 14, 452, 20, "the name takes the room beside the button");
    cellIs(row.cells[1], 480, 10, 96, 28, "the button is as wide as its text");
    row = plan(SettingsColumns::command, 240, grid, {200, 150}, 20);
    require(row.cells[1].y > row.cells[0].y + row.cells[0].height - 1 && row.cells[1].x == 74,
        "without room beside it the button goes under the name");

    row = plan(SettingsColumns::buttons, 320, grid, {120, 120, 120}, 20);
    require(row.height == 84 && row.cells[0].y == row.cells[1].y && row.cells[2].y == row.cells[0].y + 36,
        "buttons wrap to a second line");

    row = plan(SettingsColumns::segmented, 592, grid, {90, 64, 80, 72}, 20);
    cellIs(row.cells[1], 336, 10, 80, 28, "first segment");
    require(row.cells[3].x == row.cells[1].x + 2 * row.cells[1].width && row.cells[3].width == row.cells[1].width,
        "segments touch and are equal");

    row = plan(SettingsColumns::slider, 592, grid, {100, 100, 50}, 20);
    cellIs(row.cells[1], 216, 10, 284, 28, "the slider of a wide row");
    require(row.cells[1].x == plan(SettingsColumns::slider, 592, grid, {190, 100, 40}, 20).cells[1].x,
        "sliders begin together whatever their names are");

    row = plan(SettingsColumns::toggle, 592, grid, {700, 90, 700}, 20);
    require(row.height > 48 && row.cells[2].y >= row.cells[0].y + row.cells[0].height,
        "a long line under a name makes the row higher");
    row = plan(SettingsColumns::footnote, 592, grid, {900}, 16);
    require(row.height == 32 && row.cells[0].x == 16 && row.cells[0].width == 560, "a footnote is only as high as its text");

    const auto stack = stackSettingsRows({{SettingsColumns::title, false, 20}, {SettingsColumns::toggle, true, 44},
        {SettingsColumns::toggle, true, 60}, {SettingsColumns::footnote, false, 16}, {SettingsColumns::title, false, 20},
        {SettingsColumns::command, true, 48}, {SettingsColumns::gap, false, 12}, {SettingsColumns::command, true, 48}}, grid);
    require(stack.tops[0] == 4 && stack.tops[1] == 32 && stack.tops[2] == 76, "title, gap, card");
    require(stack.tops[3] == 144 && stack.tops[4] == 188 && stack.tops[5] == 216, "footnote, group gap, next card");
    require(stack.cards.size() == 3 && stack.cards[0].from == 32 && stack.cards[0].to == 136 &&
        stack.cards[2].from == 276, "a gap ends a card");
    require(stack.rules.size() == 1 && stack.rules[0] == 76, "a line between two rows of one card");
    require(stack.extent == 324 + 24, "room below the last card");
}
}

// What the plugin page adds: a switch for each permission with its details, and the picture a plugin brings.
void pluginDetail() {
    require(settingsSampleHeight(100, 14, 320) == 128, "the preview with the room around it");
    require(settingsSampleHeight(292, 14, 320) == 320 && settingsSampleHeight(291, 14, 320) == 319 &&
        settingsSampleHeight(5000, 14, 320) == 320, "a tall preview is cut");
    require(!settingsSampleCut(292, 14, 320) && settingsSampleCut(293, 14, 320), "and it is known to be cut");
    const auto grid = settingsGrid(scaled(100));
    auto row = plan(SettingsColumns::text, 592, grid, {360}, settingsSampleHeight(5000, 14, 320));
    require(row.height == 320 + 2 * grid.padY && row.cells[0].height == 320 && row.cells[0].y == grid.padY,
        "the card makes room for the whole preview");
    // The details of a permission stand under its name and leave the switch its place.
    row = plan(SettingsColumns::toggle, 320, grid, {200, 60, 200}, 40);
    require(row.cells[2].y >= row.cells[0].y + row.cells[0].height &&
        row.cells[2].x + row.cells[2].width <= row.cells[1].x && row.height >= 80 + grid.lineGap,
        "a permission with details that wrap");
}

// The store: a search, its choices, and the cards of what can be got, from the narrowest page to the widest.
void store() {
    for (const int percent : {100, 125, 150, 200, 300}) {
        const auto scale = scaled(percent);
        const auto grid = settingsGrid(scale);
        for (const int page : {settingsFrame::minWidth - settingsFrame::sidebar - 2 * settingsFrame::margin - 14,
                480, settingsFrame::contentWidest}) {
            const int width = scale(page), line = scale(18);
            const auto inside = [&](const SettingsRowPlan& made, const char* message) {
                for (std::size_t a = 0; a < made.cells.size(); ++a) {
                    const auto& cell = made.cells[a];
                    require(cell.width > 0 && cell.height > 0 && cell.x >= 0 && cell.y >= 0 &&
                        cell.x + cell.width <= width && cell.y + cell.height <= made.height, message);
                    for (std::size_t b = a + 1; b < made.cells.size(); ++b)
                        require(!overlap(cell, made.cells[b]), message);
                }
            };
            const auto search = plan(SettingsColumns::search, width, grid, {1, scale(64)}, line);
            inside(search, "the search fits");
            require(search.cells[0].height == grid.search && search.cells[1].height == grid.control,
                "the box of the search is higher than its button");
            const auto pills = plan(SettingsColumns::pills, width, grid, std::vector<int>(9, scale(72)), line);
            inside(pills, "the choices fit");
            require(pills.cells[0].x == grid.padX, "the choices start at the leading edge");
            require(pills.cells[8].y > pills.cells[0].y, "nine choices take more than one line");
            for (const auto kind : {SettingsColumns::store, SettingsColumns::hero})
                for (const int name : {60, 900})
                    for (std::size_t buttons = 0; buttons < 3; ++buttons) {
                        std::vector<int> wants{scale(name), 1, scale(260), scale(190), scale(700)};
                        wants.insert(wants.end(), buttons, scale(104));
                        const auto card = plan(kind, width, grid, wants, line);
                        inside(card, "nothing of a card is cut off or lies over another part");
                        const int tile = kind == SettingsColumns::hero ? grid.heroTile : grid.tile;
                        require(card.cells[1].width == tile && card.cells[1].height == tile, "the tile is square");
                        require(card.cells[0].y < card.cells[2].y && card.cells[2].y < card.cells[3].y &&
                            card.cells[3].y < card.cells[4].y, "the lines are in order");
                        for (std::size_t at = 5; at < card.cells.size(); ++at)
                            require(card.cells[at].height == grid.control, "buttons keep their height");
                    }
        }
    }
    // A mark that is wider than the page is cut, not laid over the edge.
    const auto grid = settingsGrid(scaled(100));
    const auto cut = plan(SettingsColumns::store, 320, grid, {80, 1, 80, 5000, 80, 5000}, 18);
    for (const auto& cell : cut.cells) require(cell.x + cell.width <= 320, "a card stays inside the page");
    // The large card is no part of a group.
    const auto stack = stackSettingsRows({{SettingsColumns::hero, false, 100}, {SettingsColumns::store, true, 80}}, grid);
    require(stack.cards.size() == 1 && stack.tops[1] == stack.tops[0] + 100 + grid.cardGap,
        "the large card stands apart from the next one");
}

int main() {
    store();
    sidebar();
    pluginDetail();
    window();
    grids();
    rows();

    require(segmentPosition(0, 2, 0) == 0 && segmentPosition(0, 2, segmentSlideMs) == 2 &&
        segmentPosition(0, 2, 100000) == 2, "a slide starts and ends on its choices");
    double previous = 0;
    for (unsigned long long at = 8; at <= segmentSlideMs; at += 8) {
        const double now = segmentPosition(0, 2, at);
        require(now >= previous && now <= 2, "a slide moves one way without overshoot");
        previous = now;
    }
    // Turning back part of the way starts from where the selection is.
    const double part = segmentPosition(0, 2, 40);
    require(segmentPosition(part, 0, 0) == part, "an interrupted slide does not jump");

    // A toggle's knob uses the same curve between off (0) and on (1), in both directions.
    require(segmentPosition(0, 1, 0) == 0 && segmentPosition(1, 0, 0) == 1 &&
        segmentPosition(1, 0, segmentSlideMs) == 0, "a toggle starts and ends on its states");
    double knob = 0;
    for (unsigned long long at = 8; at <= segmentSlideMs; at += 8) {
        const double now = segmentPosition(0, 1, at);
        require(now >= knob && now <= 1, "a toggle knob moves one way without overshoot");
        knob = now;
    }
    const double halfway = segmentPosition(0, 1, 50);
    require(halfway > 0 && halfway < 1 && segmentPosition(halfway, 0, 0) == halfway,
        "a toggle pressed again mid-slide turns back from where the knob is");

    using namespace std::chrono_literals;
    const SettingsScrollMotion::Clock::time_point start{};
    SettingsScrollMotion scroll;
    scroll.push(0, 78, 210, start);
    const int firstFrame = scroll.advance(start + 16ms);
    require(firstFrame > 0 && firstFrame < 78, "one wheel notch shows intermediate positions");
    scroll.push(firstFrame, 78, 210, start + 16ms);
    require(scroll.target == 156 && scroll.advance(start + 16ms) == firstFrame,
        "rapid wheel input accumulates travel without jumping");
    const int secondFrame = scroll.advance(start + 40ms);
    scroll.push(secondFrame, -78, 210, start + 40ms);
    require(scroll.target == 0 && scroll.advance(start + 56ms) < secondFrame,
        "a reversal drops pending travel and turns back immediately");
    require(scroll.advance(start + 200ms) == 0 && !scroll.active(), "settle at the upper edge");
    scroll.push(180, 78, 210, start);
    scroll.push(199, 78, 210, start + 60ms);
    require(scroll.started == start && scroll.advance(start + 160ms) == 210 && !scroll.active(),
        "repeated wheel input at the limit does not prolong the animation");

    const SettingsCell viewport{3,3,540,360};
    const SettingsCell nearTop{380,50,145,30},nearBottom{380,300,145,30};
    const auto below=placeSettingChoices(viewport,nearTop,6,30,5,4);
    require(!below.above,"place the list below when all choices fit");
    cellIs(below.boundsAt(nearTop),380,84,145,190,"below the field");
    cellIs(below.boundsAt(nearBottom),380,334,145,190,"stay below while scrolling toward the lower edge");

    const auto above=placeSettingChoices(viewport,nearBottom,6,30,5,4);
    require(above.above,"flip up near the bottom edge");
    cellIs(above.boundsAt(nearBottom),380,106,145,190,"above the field");
    cellIs(above.boundsAt(nearTop),380,-144,145,190,"stay above while scrolling toward the upper edge");
    cellIs(above.boundsAt({380,-80,145,30}),380,-274,145,190,"allow the list to scroll out with the field");

    const SettingsCell narrowAnchor{70,52,145,30};
    const auto clipped=placeSettingChoices({3,3,150,120},narrowAnchor,6,30,5,4);
    require(clipped.above,"use the larger side when neither fits all the options");
    cellIs(clipped.boundsAt(narrowAnchor),8,8,145,40,"fit one whole row and clamp the right edge");
}
