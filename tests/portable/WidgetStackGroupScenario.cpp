// Widgets on top of each other: which is seen, going through them, and when a drop makes a stack.
#include "desktop/widget_stack_group.h"

#include <cstdio>
#include <cstdlib>

namespace {
void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "widget-stacks: %s\n", message);
    std::exit(1);
}
struct Member {
    std::wstring key, stackId;
    int stackOrder{};
    bool stackActive{true};
    bool operator==(const Member&) const = default;
};
using Members = std::vector<Member>;
std::wstring seen(const Members& all) {
    std::wstring result;
    for (const auto& each : all) if (dx::isStackMemberVisible(each, all)) result += each.key;
    return result;
}

void checkNormalizing() {
    // Saved without anything about the front, with several, and with none.
    Members all{{L"a", L"s", 4}, {L"b", L"s", 2}, {L"c", L"", 7, false}, {L"d", L"t", 0, false}, {L"e", L"t", 0, false}};
    require(seen(all) == L"bcd", "the front before anything was put in order");
    dx::normalizeStacks(all);
    require(all[1] == Member{L"b", L"s", 0, true} && all[0] == Member{L"a", L"s", 1, false}, "one in front, counted from zero");
    require(all[2] == Member{L"c", L"", 0, true}, "one on its own keeps nothing of a stack");
    require(all[3] == Member{L"d", L"t", 0, true} && all[4] == Member{L"e", L"t", 1, false}, "the first comes to the front when none is");
    const auto once = all;
    dx::normalizeStacks(all);
    require(all == once, "putting in order twice changes nothing");
    Members alone{{L"a", L"s", 3, false}};
    require(seen(alone) == L"a", "one that is left of a stack is seen");
    dx::normalizeStacks(alone);
    require(alone[0] == Member{L"a", L"", 0, true}, "a stack of one is none");
    Members none;
    dx::normalizeStacks(none);
    require(none.empty() && !dx::cycleStack(none, L"s", 1), "no widgets");
}

void checkCycling() {
    Members all{{L"a", L"s", 0, true}, {L"x", L""}, {L"b", L"s", 1, false}, {L"c", L"s", 2, false}};
    const auto step = [&](int delta, const wchar_t* expected, const char* what) {
        require(dx::cycleStack(all, L"s", delta) && seen(all) == expected, what);
    };
    step(1, L"xb", "forward");
    step(1, L"xc", "forward again");
    step(1, L"ax", "from the last to the first");
    step(-1, L"xc", "from the first to the last");
    step(-1, L"xb", "backward");
    step(-7, L"ax", "far backward");
    step(5, L"xc", "far forward");
    require(!dx::cycleStack(all, L"s", 3) && !dx::cycleStack(all, L"s", 0) && seen(all) == L"xc", "a whole turn");
    require(!dx::cycleStack(all, L"", 1) && !dx::cycleStack(all, L"t", 1), "one on its own, or an unknown stack");
    require(dx::stackInfo(all, all[3]) == dx::WidgetStackInfo{2, 3} && dx::stackInfo(all, all[0]) == dx::WidgetStackInfo{0, 3} &&
        dx::stackInfo(all, all[1]) == dx::WidgetStackInfo{0, 1}, "which of how many");
    // The one in front can no longer be shown, as when its plugin was turned off.
    all.erase(all.begin() + 3);
    require(seen(all) == L"ax", "nothing of the stack was seen without its front");
}

void checkJoining() {
    Members all{{L"a", L""}, {L"b", L""}, {L"c", L""}, {L"d", L""}};
    require(dx::joinStack(all, 0, 1) && all[0].stackId == all[1].stackId && seen(all) == L"acd", "the one that was dropped is in front");
    require(dx::joinStack(all, 2, 1) && seen(all) == L"cd" && dx::stackInfo(all, all[2]) == dx::WidgetStackInfo{2, 3}, "onto a stack");
    require(!dx::joinStack(all, 0, 2) && !dx::joinStack(all, 1, 1) && !dx::joinStack(all, 9, 0), "onto its own stack or itself");
    require(dx::leaveStack(all, 2) && seen(all) == L"bcd" && all[2].stackId.empty(), "the next after the last is the first");
    require(dx::joinStack(all, 2, 3) && all[2].stackId != all[0].stackId, "a second stack has a name of its own");
    // From one stack to another: what is left alone stands on its own.
    require(dx::joinStack(all, 2, 0) && all[3].stackId.empty() && seen(all) == L"cd", "from one stack to another");
    require(dx::leaveStack(all, 1) && seen(all) == L"bcd", "one from behind leaves the front alone");
    require(dx::leaveStack(all, 0) && all[2].stackId.empty() && seen(all) == L"abcd" && !dx::leaveStack(all, 0), "the last two part");
}

void checkDropping() {
    const RECT target{100, 100, 300, 200};
    const auto dropped = [&](LONG x, LONG y, LONG wide, LONG high) {
        return dx::shouldGroupIntoStack({x, y, x + wide, y + high}, target);
    };
    require(dropped(100, 100, 200, 100) && dropped(199, 100, 200, 100), "more than half");
    require(!dropped(200, 100, 200, 100) && !dropped(300, 100, 200, 100) && !dropped(500, 500, 200, 100), "half, beside and away");
    require(dropped(120, 120, 50, 50) && dropped(275, 100, 51, 50) == false && dropped(274, 100, 50, 50), "half of the smaller one counts");
    require(dropped(-100, -100, 900, 900), "a larger one over it");
    require(!dx::shouldGroupIntoStack({0, 0, 0, 0}, target) && !dx::shouldGroupIntoStack({150, 150, 150, 150}, target), "without a size");
    require(dx::shouldGroupIntoStack({-32000, -32000, 32000, 32000}, {-32000, -32000, 32000, 32000}), "the largest areas");
}

void checkWheel() {
    int kept = 0;
    require(dx::stackWheelSteps(kept, 120) == 1 && dx::stackWheelSteps(kept, -240) == -2 && !kept, "whole notches");
    require(!dx::stackWheelSteps(kept, 50) && !dx::stackWheelSteps(kept, 50) && dx::stackWheelSteps(kept, 50) == 1 && kept == 30,
        "a fine wheel");
    require(!dx::stackWheelSteps(kept, -100) && dx::stackWheelSteps(kept, -20) == -1 && !kept, "turned back");
}

void checkDots() {
    for (const unsigned dpi : {96u, 120u, 144u, 192u, 288u}) for (const int count : {2, 3, 8, 20}) for (const int high : {48, 49, 87, 148, 312}) {
        const auto px = [&](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
        const RECT area{-50, 30, -50 + px(255), 30 + px(high)};
        const auto marks = dx::stackDots(area, count, dpi);
        require(marks.dots.size() == static_cast<size_t>(count), "a dot for each");
        require(marks.plate.left > area.left && marks.plate.right <= area.right && marks.plate.top >= area.top &&
            marks.plate.bottom <= area.bottom, "the marks stay on the widget");
        for (size_t i = 0; i < marks.dots.size(); ++i) {
            const auto& dot = marks.dots[i];
            require(dot.right > dot.left && dot.right - dot.left == dot.bottom - dot.top && dot.left >= marks.plate.left &&
                dot.right <= marks.plate.right && dot.top >= marks.plate.top && dot.bottom <= marks.plate.bottom, "a dot lies on the plate");
            require(!i || dot.top > marks.dots[i - 1].top, "from the top");
            require(!i || dot.top >= marks.dots[i - 1].bottom, "dots overlap");
            const POINT at{(dot.left + dot.right) / 2, (dot.top + dot.bottom) / 2};
            require(dx::stackDotAt(area, count, dpi, at) == static_cast<int>(i), "a press on a dot");
        }
        require(!dx::stackDotAt(area, count, dpi, {area.left + 5, (area.top + area.bottom) / 2}), "a press beside the marks");
    }
    require(dx::stackDots({0, 0, 200, 100}, 1, 96).dots.empty() && !dx::stackDotAt({0, 0, 200, 100}, 1, 96, {195, 50}), "one alone has no marks");
}
}

int main() {
    checkNormalizing();
    checkCycling();
    checkJoining();
    checkDropping();
    checkWheel();
    checkDots();
}
