#include "desktop/widget_stack_group.h"
#include "plugins/widget_history.h"
#include "plugins/widget_place.h"
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
void require(bool value, const std::string& what) {
    if (value) return;
    std::fprintf(stderr, "failed: %s\n", what.c_str());
    std::exit(1);
}
std::string text(const std::vector<LONG>& values) {
    std::string result = "[";
    for (const LONG value : values) result += std::to_string(value) + " ";
    return result + "]";
}

const SIZE work{1000, 600};
const RECT neighbor{300, 200, 500, 320}; // 200 x 120, centre 400 / 260.

void spot(const char* what, SIZE size, POINT wanted, const std::vector<RECT>& others, LONG x, LONG y,
    const std::vector<LONG>& columns, const std::vector<LONG>& rows, bool loose = false) {
    const auto got = dx::alignWidgetSpot(work, size, wanted, others, loose);
    require(got.spot.x == x && got.spot.y == y, std::string(what) + ": spot " + std::to_string(got.spot.x) + "," +
        std::to_string(got.spot.y));
    require(got.columns == columns, std::string(what) + ": columns " + text(got.columns));
    require(got.rows == rows, std::string(what) + ": rows " + text(got.rows));
}

void checkMoveMarks() {
    const SIZE size{160, 80};
    const std::vector<RECT> others{neighbor};
    // Each edge and the centre of the other widget, and a gap beside it, upright.
    spot("left edges", size, {305, 450}, others, 300, 448, {300}, {});
    spot("right edges", size, {335, 450}, others, 340, 448, {500}, {});
    spot("centres", size, {322, 450}, others, 320, 448, {400}, {});
    spot("right of it", size, {521, 450}, others, 516, 448, {516}, {});
    spot("left of it", size, {119, 450}, others, 124, 448, {284}, {});
    // The same, level.
    spot("top edges", size, {700, 197}, others, 704, 200, {}, {200});
    spot("bottom edges", size, {700, 243}, others, 704, 240, {}, {320});
    spot("middles", size, {700, 222}, others, 704, 220, {}, {260});
    spot("below it", size, {700, 340}, others, 704, 336, {}, {336});
    spot("above it", size, {700, 100}, others, 704, 104, {}, {184});
    // The work area: its edges and its middle.
    spot("upper left", size, {5, 6}, {}, 0, 0, {0}, {0});
    spot("lower right", size, {836, 515}, {}, 840, 520, {1000}, {600});
    spot("centre of the screen", size, {426, 255}, {}, 420, 260, {500}, {300});
    // Two widgets of one size on top of each other line up at every edge at once.
    spot("same size", {200, 120}, {303, 450}, others, 300, 448, {300, 500, 400}, {});
}

void checkMoveReach() {
    const SIZE size{160, 80};
    const std::vector<RECT> others{neighbor};
    // Within 8 the mark wins over the grid; farther than that the grid is used.
    spot("eight away", size, {308, 450}, others, 300, 448, {300}, {});
    spot("nine away", size, {309, 450}, others, 304, 448, {}, {});
    // The nearer of two marks, and on a tie the one of the widget listed first.
    const std::vector<RECT> two{{300, 0, 420, 100}, {310, 400, 430, 500}};
    spot("nearest", {120, 48}, {307, 200}, two, 310, 208, {310, 430, 370}, {});
    spot("tie", {120, 48}, {305, 200}, two, 300, 208, {300, 420, 360}, {});
    // A mark outside the work area is not one: nothing is left of a widget at the left edge.
    spot("no room beside", size, {0, 450}, {{100, 200, 300, 320}}, 0, 448, {0}, {});
    // Loose, for Alt: neither marks nor grid, only inside the work area.
    spot("loose", size, {303, 197}, others, 303, 197, {}, {}, true);
    spot("loose outside", size, {-40, 900}, others, 0, 520, {}, {}, true);
    spot("by one", size, {301, 201}, others, 301, 201, {}, {}, true);
    // Kept inside by the edge of the screen, which the line shows even from far outside.
    spot("pushed to the edge", size, {2000, -500}, {}, 840, 0, {1000}, {0});
    // Larger than the screen: the corner.
    const auto huge = dx::alignWidgetSpot({100, 100}, {200, 200}, {50, 50}, others, false);
    require(huge.spot.x == 0 && huge.spot.y == 0, "larger than the screen");
}

void size(const char* what, POINT corner, SIZE wanted, const std::vector<RECT>& others, LONG wide, LONG tall,
    const std::vector<LONG>& columns, const std::vector<LONG>& rows, bool loose = false) {
    const auto got = dx::alignWidgetSize(work, corner, wanted, others, loose);
    require(got.size.cx == wide && got.size.cy == tall, std::string(what) + ": size " + std::to_string(got.size.cx) +
        "," + std::to_string(got.size.cy));
    require(got.columns == columns, std::string(what) + ": columns " + text(got.columns));
    require(got.rows == rows, std::string(what) + ": rows " + text(got.rows));
}

void checkSizeMarks() {
    const std::vector<RECT> others{neighbor};
    size("to the right edge", {100, 400}, {405, 100}, others, 400, 96, {500}, {});
    size("to the centre", {100, 400}, {296, 100}, others, 300, 96, {400}, {});
    size("to a gap before it", {100, 400}, {180, 100}, others, 184, 96, {284}, {});
    size("to the bottom edge", {600, 100}, {200, 217}, others, 208, 220, {}, {320});
    size("to the middle", {600, 100}, {200, 155}, others, 208, 160, {}, {260});
    size("to the end of the screen", {700, 380}, {295, 216}, {}, 300, 220, {1000}, {600});
    size("to the middle of the screen", {100, 100}, {405, 196}, {}, 400, 200, {500}, {300});
    size("grid", {0, 0}, {239, 119}, {}, 240, 112, {}, {});
    // What a widget may be given comes first: a mark under the smallest or over the largest does not count.
    size("too narrow for the mark", {200, 400}, {95, 40}, {{0, 0, 300, 120}}, 120, 48, {}, {});
    size("over the largest", {0, 0}, {497, 497}, {}, 480, 480, {}, {});
    size("what is left of the screen", {900, 560}, {400, 400}, {}, 120, 48, {}, {});
    size("loose", {100, 400}, {401, 101}, others, 401, 101, {}, {}, true);
    size("loose and small", {100, 400}, {10, 900}, others, 120, 200, {}, {}, true);
}

// The pixels of a work area at a scale, and back.
void checkScales() {
    const RECT primary{0, 0, 1920, 1032};
    const RECT left{-2560, -200, 0, 1192};   // A display left of and above the primary one.
    for (const UINT scale : {96u, 120u, 144u, 192u}) {
        for (const RECT& area : {primary, left}) {
            const SIZE room = dx::widgetRoom(area, scale);
            require(room.cx == MulDiv(area.right - area.left, 96, static_cast<int>(scale)), "room");
            const RECT pixels = dx::widgetPixels(area, {16, 32, 256, 152}, scale);
            require(pixels.left == area.left + MulDiv(16, scale, 96) && pixels.top == area.top + MulDiv(32, scale, 96) &&
                pixels.right == area.left + MulDiv(256, scale, 96) &&
                pixels.bottom == area.top + MulDiv(152, scale, 96), "pixels at " + std::to_string(scale));
            // A place kept in DIP comes back from the screen unchanged.
            for (LONG dip = 0; dip <= 900; ++dip) {
                const RECT at = dx::widgetPixels(area, {dip, dip, dip, dip}, scale);
                const POINT back = dx::widgetDip(area, {at.left, at.top}, scale);
                require(back.x == dip && back.y == dip, "round trip " + std::to_string(dip) + " at " +
                    std::to_string(scale));
            }
            // A widget at the lower right corner is at most the rounding of one pixel past the work area.
            const RECT corner = dx::widgetPixels(area, {room.cx - 240, room.cy - 120, room.cx, room.cy}, scale);
            require(corner.right <= area.right + 1 && corner.bottom <= area.bottom + 1, "corner");
        }
    }
    // Odd sizes round the same way whatever the scale; never more than one pixel over.
    for (const UINT scale : {96u, 120u, 144u, 168u, 192u}) {
        for (LONG extent = 799; extent <= 1201; ++extent) {
            const RECT area{-extent, 0, 0, extent};
            const SIZE room = dx::widgetRoom(area, scale);
            const RECT whole = dx::widgetPixels(area, {0, 0, room.cx, room.cy}, scale);
            require(std::abs(whole.right - area.right) <= 1 && std::abs(whole.bottom - area.bottom) <= 1,
                "odd size " + std::to_string(extent) + " at " + std::to_string(scale));
        }
    }
    // The primary display is placed with the same pixels as before: what p() made of the DIP of its work area.
    for (const UINT dpi : {96u, 120u, 144u, 192u}) {
        for (int percent = 80; percent <= 130; ++percent) {
            const UINT scale = dx::scaledDpi(dpi, percent);
            const auto p = [&](int value) { return dx::dip(value, scale); };
            const RECT area{0, 54, 1920, 1032};
            const SIZE room = dx::widgetRoom(area, scale);
            require(room.cx == MulDiv(1920, 96, p(96)) && room.cy == MulDiv(978, 96, p(96)), "room as before");
            const RECT spot{17, 33, 257, 153};
            const RECT pixels = dx::widgetPixels(area, spot, scale);
            require(pixels.left == area.left + p(17) && pixels.top == area.top + p(33) &&
                pixels.right == area.left + p(257) && pixels.bottom == area.top + p(153), "pixels as before");
        }
    }
}

// Dragging from one display to another.
void checkDragOrigin() {
    const RECT box{100, 200, 340, 320};
    // The same scale: the box moves with the pointer, as it always did.
    POINT got = dx::widgetDragOrigin({900, 500}, {150, 220}, box, 96, 96);
    require(got.x == 850 && got.y == 480, "same scale");
    // To a display of twice the scale the pointer holds the same part of the widget.
    got = dx::widgetDragOrigin({-900, 500}, {150, 220}, box, 96, 192);
    require(got.x == -1000 && got.y == 460, "to 200%");
    got = dx::widgetDragOrigin({900, -500}, {200, 260}, box, 192, 96);
    require(got.x == 850 && got.y == -530, "to 100%");
    got = dx::widgetDragOrigin({900, 500}, {220, 260}, box, 144, 120);
    require(got.x == 800 && got.y == 450, "150% to 125%");
}

// Displays of different scales and at negative coordinates, through the same steps the application takes.
void checkMixedDisplays() {
    struct Display { RECT work; UINT scale; };
    const Display displays[]{{{0, 0, 1920, 1032}, 96}, {{-2560, -360, 0, 1032}, 144}, {{1920, 0, 3200, 984}, 120},
        {{0, -2160, 3840, -48}, 192}};
    for (const auto& display : displays) {
        const SIZE room = dx::widgetRoom(display.work, display.scale);
        const RECT wanted{display.work.right - 10, display.work.bottom - 10, 0, 0};
        const POINT at = dx::widgetDip(display.work, {wanted.left, wanted.top}, display.scale);
        const auto snapped = dx::alignWidgetSpot(room, {240, 120}, at, {}, false);
        require(snapped.spot.x == room.cx - 240 && snapped.spot.y == room.cy - 120, "kept on its display");
        const RECT pixels = dx::widgetPixels(display.work,
            {snapped.spot.x, snapped.spot.y, snapped.spot.x + 240, snapped.spot.y + 120}, display.scale);
        require(pixels.right - pixels.left == MulDiv(240, display.scale, 96) &&
            pixels.bottom - pixels.top == MulDiv(120, display.scale, 96), "size at its scale");
        require(pixels.left >= display.work.left && pixels.top >= display.work.top &&
            pixels.right <= display.work.right + 1 && pixels.bottom <= display.work.bottom + 1, "inside");
    }
    // A widget saved for a larger display is shown inside a smaller one, and its saved place is not needed again.
    const RECT saved{1500, 900, 1900, 1100};
    const RECT shown = dx::keepWidgetInside(dx::widgetRoom(displays[0].work, 192), saved);
    require(shown.left == 560 && shown.top == 316 && shown.right == 960 && shown.bottom == 516, "shown inside");
}

dx::WidgetPlaces places(int x, int width = 240) {
    return {{L"test", L"one", L"", x, 16, width, 120}, {L"test", L"two", L"\\\\?\\DISPLAY", 400, 16, 240, 120}};
}

void checkHistory() {
    dx::WidgetHistory history;
    auto now = places(0);
    require(!history.canUndo() && !history.canRedo() && !history.undo(now) && !history.redo(now) && now == places(0),
        "empty");
    history.record(places(0), places(0));
    require(!history.canUndo(), "an operation that changed nothing");
    history.record(places(0), places(16));
    history.record(places(16), places(32));
    now = places(32);
    require(history.undo(now) && now == places(16) && history.canUndo() && history.canRedo(), "undo");
    require(history.undo(now) && now == places(0) && !history.canUndo(), "undo to the start");
    require(history.redo(now) && now == places(16) && history.redo(now) && now == places(32) && !history.canRedo(),
        "redo");
    // One that only left its corner is a change, and undo puts it back there.
    {
        dx::WidgetHistory corners;
        dx::WidgetPlaces stood{{L"", L"clock", L"", 16, 16, 255, 148, true}}, left = stood;
        left[0].automatic = false;
        left[0].size = L"large";
        corners.record(stood, left);
        auto shown = left;
        require(corners.undo(shown) && shown == stood && corners.redo(shown) && shown == left, "corner");
    }
    // So is one that was added or taken away, at the place it has.
    {
        dx::WidgetHistory added;
        dx::WidgetPlaces absent{{L"", L"clock-2", L"", 16, 16, 255, 148}}, present = absent;
        absent[0].visible = false;
        added.record(absent, present);
        auto shown = present;
        require(added.undo(shown) && shown == absent && added.redo(shown) && shown == present, "added");
    }
    // And one that only came to the front of its stack, or left it.
    {
        dx::WidgetHistory stacked;
        dx::WidgetPlaces before = places(0), after = before;
        for (auto* all : {&before, &after}) for (auto& place : *all) place.stackId = L"stack-1";
        before[1].stackActive = after[0].stackActive = false;
        stacked.record(before, after);
        auto parted = after;
        for (auto& place : parted) dx::clearStack(place);
        stacked.record(after, parted);
        auto shown = parted;
        require(parted[0].stackActive && stacked.undo(shown) && shown == after && stacked.undo(shown) && shown == before &&
            stacked.redo(shown) && shown == after, "stack");
    }
    // A new operation drops what was undone; one that changes nothing does not.
    require(history.undo(now), "undo");
    history.record(now, now);
    require(history.canRedo(), "nothing changed keeps redo");
    history.record(now, places(48));
    require(!history.canRedo(), "a new operation drops redo");
    now = places(48);
    require(history.undo(now) && now == places(16), "after the new operation");
    history.clear();
    require(!history.canUndo() && !history.canRedo(), "cleared");
    // A change of another display or size alone is a change.
    auto elsewhere = places(0);
    elsewhere[1].monitor.clear();
    history.record(places(0), elsewhere);
    require(history.canUndo(), "display changed");
    history.clear();
    history.record(places(0), places(0, 256));
    require(history.canUndo(), "size changed");

    // Keys that follow each other on one widget are one step.
    history.clear();
    history.record(places(0), places(16), L"one move");
    history.record(places(16), places(32), L"one move");
    history.record(places(32), places(32), L"one move"); // At the edge: nothing, and the run goes on.
    history.record(places(32), places(48), L"one move");
    now = places(48);
    require(history.undo(now) && now == places(0) && !history.canUndo(), "one step for a run");
    require(history.redo(now) && now == places(48), "redo of a run");
    // Another kind of key, or anything in between, starts a new step.
    history.clear();
    history.record(places(0), places(16), L"one move");
    history.record(places(16), places(16, 256), L"one size");
    history.record(places(16, 256), places(32, 256), L"one move");
    history.endRun();
    history.record(places(32, 256), places(48, 256), L"one move");
    history.record(places(48, 256), places(64, 256));      // A drag.
    history.record(places(64, 256), places(80, 256), L"one move");
    now = places(80, 256);
    const dx::WidgetPlaces steps[]{places(64, 256), places(48, 256), places(32, 256), places(16, 256), places(16),
        places(0)};
    for (const auto& expected : steps) require(history.undo(now) && now == expected, "separate steps");
    require(!history.canUndo(), "no more steps");
    // Undo and redo end a run as well.
    history.clear();
    history.record(places(0), places(16), L"one move");
    history.record(places(16), places(32));
    now = places(32);
    require(history.undo(now), "undo");
    history.record(now, places(48), L"one move");
    now = places(48);
    require(history.undo(now) && now == places(16), "a new run after undo");
    // A run that returns to where it began is no step.
    history.clear();
    history.record(places(0), places(16), L"one move");
    history.record(places(16), places(0), L"one move");
    require(!history.canUndo(), "there and back");
    history.record(places(0), places(16), L"one move");
    require(history.canUndo(), "and on");

    // At most 50 steps; the oldest go first.
    history.clear();
    for (int step = 0; step < 60; ++step) history.record(places(step), places(step + 1));
    const auto checkFifty = [&](int last) {
        now = places(last);
        int count = 0;
        while (history.undo(now)) ++count;
        require(count == static_cast<int>(dx::widgetHistorySteps) && count == 50 && now == places(last - 50),
            "expected fifty steps ending at " + std::to_string(last) + ", got " + std::to_string(count));
        count = 0;
        while (history.redo(now)) ++count;
        require(count == 50 && now == places(last), "fifty steps again");
    };
    checkFifty(60);
    // At the limit, going back to the start of a run still costs no step.
    history.record(places(60), places(61), L"one move");
    history.record(places(61), places(60), L"one move");
    checkFifty(60);
    history.record(places(60), places(61), L"one move");
    checkFifty(61); // Undo ends the run.
    history.record(places(61), places(62), L"one move");
    history.record(places(62), places(63), L"two move");
    history.record(places(63), places(62), L"two move");
    checkFifty(62); // Only the second run came back.
    history.record(places(62), places(63), L"one move");
    history.record(places(63), places(64)); // A drag after a run.
    checkFifty(64);
}
}

// An arrow moves or sizes along its own axis: the other one keeps its value, even off the grid or near a mark.
void checkEdges() {
    using dx::WidgetEdge;
    const SIZE size{200, 100};
    const POINT at{333, 222};
    const auto is = [&](WidgetEdge edge, LONG covered, LONG x, LONG y, const char* what) {
        const POINT got = dx::widgetEdgeSpot(work, size, at, edge, covered);
        require(got.x == x && got.y == y, std::string("edge ") + what);
    };
    is(WidgetEdge::left, 0, 16, 222, "left");
    is(WidgetEdge::centre, 0, 400, 222, "centre");
    is(WidgetEdge::right, 0, 784, 222, "right");
    is(WidgetEdge::top, 0, 333, 16, "top");
    is(WidgetEdge::top, 40, 333, 56, "top under the bar");
    is(WidgetEdge::middle, 0, 333, 250, "middle");
    is(WidgetEdge::middle, 40, 333, 270, "middle of what the bar leaves");
    is(WidgetEdge::bottom, 40, 333, 484, "bottom");
    const POINT large = dx::widgetEdgeSpot(work, {1200, 700}, at, WidgetEdge::right);
    require(large.x == 0 && large.y == 0, "a widget larger than the work area starts at its corner");
}

void checkHeldAxis() {
    const dx::WidgetAxes across{true, false}, down{false, true};
    const SIZE widget{200, 100};
    const std::vector<RECT> below{{600, 405, 800, 505}}; // Its top is two DIP under the widget's.

    // Right from y = 403. Asked for both axes, the grid or the partner would pull y along.
    require(dx::alignWidgetSpot(work, widget, {116, 403}, {}).spot.y == 400, "control: the grid moves y");
    require(dx::alignWidgetSpot(work, widget, {116, 403}, below).spot.y == 405, "control: the partner moves y");
    for (const auto& others : {std::vector<RECT>{}, below}) {
        const auto snap = dx::alignWidgetSpot(work, widget, {116, 403}, others, false, across);
        require(snap.spot.x == 112 && snap.spot.y == 403, "right keeps y");
        require(snap.rows.empty(), "no line for the axis that was not asked for");
    }
    const auto lower = dx::alignWidgetSpot(work, widget, {103, 419}, {}, false, down);
    require(lower.spot.x == 103 && lower.spot.y == 416 && lower.columns.empty(), "down keeps x");

    dx::WidgetPlace placed{L"p", L"w", L"", 100, 900, 200, 100}; // Saved lower than it can be shown.
    dx::moveWidgetPlace(placed, L"", {112, 500}, across);
    require(placed.x == 112 && placed.y == 900, "the saved y stays with a move to the side");
    dx::moveWidgetPlace(placed, L"", {112, 480}, down);
    require(placed.x == 112 && placed.y == 480, "and is written by a move up or down");
    dx::moveWidgetPlace(placed, L"other", {20, 30}, across);
    require(placed.monitor == L"other" && placed.x == 20 && placed.y == 30, "another display takes both");

    // The same for Shift with an arrow. 103 high: the grid would make it 96, the partner's bottom 105.
    const std::vector<RECT> beside{{600, 145, 800, 205}};
    require(dx::alignWidgetSize(work, {100, 100}, {216, 103}, {}).size.cy == 96, "control: the grid sizes y");
    require(dx::alignWidgetSize(work, {100, 100}, {216, 103}, beside).size.cy == 105,
        "control: the partner sizes y");
    const auto wider = dx::alignWidgetSize(work, {100, 100}, {216, 103}, beside, false, across);
    require(wider.size.cx == 224 && wider.size.cy == 103 && wider.rows.empty(), "wider keeps the height");
    const auto taller = dx::alignWidgetSize(work, {100, 100}, {203, 119}, {}, false, down);
    require(taller.size.cx == 203 && taller.size.cy == 112 && taller.columns.empty(), "taller keeps the width");
    const auto fine = dx::alignWidgetSize(work, {100, 100}, {201, 40}, {}, true, across);
    require(fine.size.cx == 201 && fine.size.cy == 40, "one DIP steps keep the other side too");

    dx::WidgetPlace sized{L"p", L"w", L"", 100, 900, 200, 640}; // Shown shorter and higher than it is saved.
    dx::sizeWidgetPlace(sized, RECT{100, 120, 300, 600}, SIZE{224, 480}, across, true);
    require(sized.x == 100 && sized.y == 900 && sized.width == 224 && sized.height == 640,
        "a wider widget keeps the saved y and height");
}

// The place of a widget shown on the primary display because its own is away.
void checkSizeWhileAway() {
    const RECT shown{800, 500, 1000, 600};
    dx::WidgetPlace placed{L"p", L"w", L"gone", 900, 700, 200, 100};
    dx::sizeWidgetPlace(placed, shown, SIZE{160, 80}, {}, false);
    require(placed.monitor == L"gone" && placed.x == 900 && placed.y == 700, "resizing keeps the saved place");
    require(placed.width == 160 && placed.height == 80, "and takes the size");
    dx::sizeWidgetPlace(placed, shown, SIZE{160, 80}, {}, true);
    require(placed.x == 900 && placed.y == 700, "a size that stays moves nothing");
    dx::sizeWidgetPlace(placed, shown, SIZE{176, 80}, {}, true);
    require(placed.x == 800 && placed.y == 500 && placed.width == 176, "on screen, what is seen becomes the place");
}

void checkWithinWorkArea() {
    const auto same = [](const RECT& a, const RECT& b) { return EqualRect(&a, &b) != FALSE; };
    const RECT primary{0, 0, 1920, 1040}, left{-1920, -200, 0, 840};
    require(same(dx::keepWidgetWithin(primary, {300, 300, 860, 390}), {300, 300, 860, 390}), "one that fits stays");
    require(same(dx::keepWidgetWithin(primary, {1600, 1000, 2160, 1090}), {1360, 950, 1920, 1040}),
        "over the lower right corner");
    require(same(dx::keepWidgetWithin(left, {-2000, -250, -1440, -160}), {-1920, -200, -1360, -110}),
        "over the upper left corner of a display left of the primary one");
}

// The work area changes as the top bar is resized and as the Dock comes and goes.
void checkWorkAreaChange() {
    const RECT open{0, 81, 2560, 1447}, docked{0, 81, 2560, 1328};
    require(dx::widgetPlaceOutdated(open, {0, 97, 2560, 1447}), "a taller top bar moves every place down");
    require(dx::widgetPlaceOutdated(open, {0, 0, 2560, 1447}), "no top bar moves it up");
    require(dx::widgetPlaceOutdated(open, {60, 81, 2560, 1447}), "a band at the left moves it aside");
    require(!dx::widgetPlaceOutdated(open, open), "a report without a change");
    require(!dx::widgetPlaceOutdated(open, docked), "the Dock coming moves nothing");
    // One that was placed while the Dock was there goes back, and then stays through any number of visits.
    RECT placed = docked;
    int moved = 0;
    for (int visit = 0; visit < 3; ++visit)
        for (const RECT& now : {open, docked})
            if (dx::widgetPlaceOutdated(placed, now)) { placed = now; ++moved; }
    require(moved == 1 && EqualRect(&placed, &open), "back once, not to and fro");
}

// What queueDeskPlacement, its timer and syncDeskWidgets do with the mark. The bar and a drag are seen to by
// whichever placement takes it.
void checkDisplayChange() {
    dx::WidgetDisplayChange change;
    int seenTo = 0;
    const auto placement = [&] { if (change.take()) ++seenTo; };
    const auto timer = [&] { if (change.pending()) placement(); };
    placement();
    require(seenTo == 0, "a placement without a change leaves the bar alone");
    change.ask();
    timer();
    require(seenTo == 1, "the timer's placement sees to it");
    change.ask();
    placement(); // Another one got there first.
    timer();
    require(seenTo == 2, "once, by whichever came first");
    change.ask();
    change.ask();
    timer();
    timer();
    require(seenTo == 3, "two reports of one change are answered once");
}

void checkFreeSpace() {
    const SIZE tile{200, 100};
    const auto place = [&](SIZE area, const std::vector<RECT>& taken, LONG x, LONG y) {
        const POINT found = dx::freeWidgetSpot(area, tile, taken);
        require(found.x == x && found.y == y, "free spot " + std::to_string(found.x) + "," + std::to_string(found.y));
    };
    place(work, {{700, 0, 1000, 600}}, 352, 16); // Keep the usual column order.
    // The only free space is between the columns sampled from the right.
    place({600, 300}, {{0, 0, 200, 300}, {432, 0, 600, 300}}, 216, 16);
    // The only free space starts between two vertical grid lines.
    place({300, 300}, {{0, 0, 300, 89}, {0, 221, 300, 300}}, 84, 105);
    // Room for it, but not for the whole margins: closer to the others instead of over them.
    place({600, 300}, {{0, 0, 200, 300}, {430, 0, 600, 300}}, 215, 15);
    place({600, 300}, {{0, 0, 200, 300}, {400, 0, 600, 300}}, 200, 0);
    place({300, 300}, {{0, 0, 300, 95}, {0, 205, 300, 300}}, 95, 100);
    place({600, 300}, {{0, 0, 200, 300}, {399, 0, 600, 300}}, 384, 16); // One short.
    place({220, 110}, {}, 4, 10); // Less room than the margins.
    place({120, 80}, {}, 0, 0);
    place(work, {{0, 0, 1000, 600}}, 784, 16); // Full.
}

int main() {
    checkFreeSpace();
    checkEdges();
    checkHeldAxis();
    checkSizeWhileAway();
    checkWithinWorkArea();
    checkWorkAreaChange();
    checkDisplayChange();
    checkMoveMarks();
    checkMoveReach();
    checkSizeMarks();
    checkScales();
    checkDragOrigin();
    checkMixedDisplays();
    checkHistory();
    return 0;
}
