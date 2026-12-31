#include "app/tool/launcher_tiles.h"
#include "app/tool/launcher_layout.h"
#include <cstdio>

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
struct Mock {
    int fail{}, begins{}, queued{}, ends{}, direct{};
    bool scrolling{}, refuseFirst{};
} state;
}

HDWP BeginDeferWindowPos(int) {
    ++state.begins;
    return state.fail == 1 ? nullptr : &state.queued;
}
HDWP DeferWindowPos(HDWP batch, HWND, HWND, int, int, int, int, UINT) {
    ++state.queued;
    return state.fail == 2 && state.queued == 2 ? nullptr : batch;
}
bool EndDeferWindowPos(HDWP) {
    ++state.ends;
    return state.fail != 3;
}
bool SetWindowPos(HWND tile, HWND, int x, int y, int w, int h, UINT flags) {
    require(bool(flags & SWP_NOREDRAW) != state.scrolling, "wrong redraw mode");
    if (++state.direct == 1 && state.refuseFirst) return false;
    tile->shown = (flags & SWP_SHOWWINDOW) != 0;
    tile->box = {x, y, x+w, y+h};
    return true;
}
int main() {
    for (const auto count : {0u, 1u, 5u, 11u, 12u, 13u, 200u}) {
        const auto grid = dx::launcher::measure(361, 175, 100, 80, count, false);
        require(grid.poolSize() == std::min(count, 12u), "do not allocate unused buttons");
        for (int offset = 0; offset <= grid.maximum(); ++offset)
            require(grid.last(offset) - grid.first(offset) <= grid.poolSize(), "pool covers partial rows");
    }
    Button viewport;
    const auto bounds = [](size_t slot) { return RECT{static_cast<int>(slot), 12, 40, 36}; };
    using dx::launcher::positionTiles;
    require(positionTiles({}, 0, nullptr, bounds) && !state.begins, "empty batch");
    for (int fail = 0; fail <= 3; ++fail) {
        state = {fail};
        Button a, b, c{true}, d;
        require(positionTiles({&a,&b,&c,&d}, 2, nullptr, bounds), "batch or fallback failed");
        require(state.begins == 1 && state.ends == (fail == 0 || fail == 3), "invalid batch committed");
        if (!fail) require(!state.direct && state.queued == 3, "unneeded moves");
        else require(state.direct == 3 && a.shown && b.shown && b.box.left == 1 && a.box.top == 12 &&
            !c.shown && !d.shown, "lost move before failure or incorrect visibility");
    }
    state = {1};
    state.scrolling = state.refuseFirst = true;
    Button kept{true, bounds(0)}, refused, last;
    require(!positionTiles({&kept,&refused,&last}, 3, &viewport, bounds) &&
        state.direct == 2 && !refused.shown && last.shown, "skips unchanged and continues past direct failure");
    // Full-screen cold start (0 visible tiles) keeps hidden tiles untouched, then binds them once ready.
    state = {};
    Button coldA, coldB;
    require(positionTiles({&coldA,&coldB}, 0, nullptr, bounds) && !state.queued && state.begins == 1 && state.ends == 1,
        "hidden tiles need no moves while empty");
    state = {};
    require(positionTiles({&coldA,&coldB}, 2, nullptr, bounds) && state.queued == 2 && !state.direct,
        "cold-start tiles are queued once visible");
}
