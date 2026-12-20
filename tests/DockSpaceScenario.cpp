#include "app/dock/dock_space.h"

#include <cstdio>

// Plain values only. This scenario never creates a window or changes the work area.
namespace {
using namespace dx;

int failures = 0;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        ++failures;
    }
}

void checkStates() {
    // suppressed, alwaysShown, overlapped, forced, menuOpen
    require(dockState({false, false, false, false, false}) == DockState::expanded, "a clear Dock stays expanded");
    require(dockState({false, false, true, false, false}) == DockState::collapsed, "an overlapped Dock collapses");
    require(dockState({false, false, true, true, false}) == DockState::peek, "the bottom edge only peeks");
    require(dockState({false, false, true, false, true}) == DockState::peek, "a menu keeps a peek");
    require(dockState({false, true, true, false, false}) == DockState::expanded, "always shown ignores overlap");
    require(dockState({true, true, false, true, true}) == DockState::hidden, "full screen hides the Dock");
    require(dockState({false, false, false, true, true}) == DockState::expanded, "forced without overlap stays expanded");
    require(dockVisible(DockState::peek) && dockVisible(DockState::expanded), "peek and expanded are drawn");
    require(!dockVisible(DockState::hidden) && !dockVisible(DockState::collapsed), "hidden and collapsed are not drawn");
}

void checkWishes() {
    require(dockSpaceWanted(DockState::expanded) == std::optional(true), "an expanded Dock needs room");
    require(dockSpaceWanted(DockState::collapsed) == std::optional(false), "a collapsed Dock must release the room");
    require(dockSpaceWanted(DockState::peek) == std::optional(false), "a peek must not resize windows");
    require(!dockSpaceWanted(DockState::hidden), "a full-screen app must not see the work area change");
}

void checkSettling() {
    SettledChange change;
    require(!change.update(true, false, false, 1000) && change.pending(), "a new wish waits");
    require(!change.update(true, false, false, 1000 + SettledChange::settleMs - 1), "applied too early");
    require(change.update(true, false, false, 1000 + SettledChange::settleMs), "a settled wish was not applied");
    require(!change.pending(), "an applied wish stayed pending");

    // Rapid toggling never applies anything.
    bool applied = false;
    for (ULONGLONG at = 0; at < 4000; at += 100)
        applied = change.update((at / 100) % 2 == 0, false, false, at) || applied;
    require(!applied, "rapid toggling changed the work area");

    change.reset();
    change.update(true, false, false, 0);
    require(!change.update(true, false, true, 1000), "applied while a drag or animation was in progress");
    require(!change.update(true, false, false, 1000 + SettledChange::settleMs - 1), "the wait did not restart after busy");
    require(change.update(true, false, false, 1000 + SettledChange::settleMs), "not applied after the drag ended");

    change.update(true, false, false, 0);
    require(!change.update(true, true, false, 10'000) && !change.pending(), "nothing to change must clear the wish");
}

void checkPreviewLayout() {
    const auto wide = dockPreviewLayout({1920, 540}, {250, 166}, 126, 8, 36);
    require(wide && wide->card.cx == 266 && wide->card.cy == 114, "wide sources use a shallow card");
    const auto tall = dockPreviewLayout({600, 1000}, {250, 166}, 126, 8, 36);
    require(tall && tall->card.cx == 126 && tall->card.cy == 210, "portrait sources use a narrow card");
    require(tall && tall->image.top == 36 && tall->image.bottom + 8 == tall->card.cy,
        "the title and button occupy a separate row above the thumbnail");
    require(!dockPreviewLayout({0, 100}, {250, 166}, 126, 8, 36), "invalid source geometry has no layout");
}

void checkPreviewInteraction() {
    const RECT preview{-600, 600, -330, 760};
    require(dockPreviewContains(preview, 780, {-470, 700}), "the preview itself keeps the Dock open");
    require(dockPreviewContains(preview, 780, {-450, 772}), "crossing the gap keeps the preview open");
    require(!dockPreviewContains(preview, 780, {-300, 772}), "beside the preview is outside the gap");
    require(!dockPreviewContains(preview, 780, {-450, 780}), "the gap ends where the Dock begins");
    require(!dockPreviewContains({}, 780, {0, 740}), "a missing preview has no interactive gap");
}

void checkGeometry() {
    const RECT monitor{0, 0, 2560, 1600}, work{0, 81, 2560, 1528};
    require(dockBottomEdge(monitor, work, true, std::nullopt) == 1600, "hidden taskbar: the Dock stands on the screen");
    require(dockBottomEdge(monitor, work, true, 1600) == 1600, "hidden taskbar with a reservation");
    require(dockBottomEdge(monitor, work, false, std::nullopt) == 1528, "visible taskbar: the Dock stands on it");
    const RECT reservedWork{0, 81, 2560, 1409};
    require(dockBottomEdge(monitor, reservedWork, false, 1528) == 1528, "the Dock climbed on its own reservation");
    const RECT indicator{1226,1591,1334,1597};
    auto marker=dockIndicatorRect(monitor,1600,108,6,3);
    require(EqualRect(&marker,&indicator), "indicator must be centered at 150% DPI and fit in the Dock margin");
    marker=dockIndicatorRect({-1920,-200,0,880},810,72,4,2);
    const RECT secondary{-996,804,-924,808};
    require(EqualRect(&marker,&secondary), "indicator must follow the actual edge on a negative-origin display");

    // 150%: Dock 101 high, 12 margin, 6 gap.
    auto strip = dockReservation({0, 1600, 2560, 1600}, 1600, 101, 12, 6);
    require(strip.top == 1481 && strip.bottom == 1600 && strip.left == 0 && strip.right == 2560, "hidden taskbar strip");
    strip = dockReservation({0, 1528, 2560, 1528}, 1528, 101, 12, 6);
    require(strip.top == 1409 && strip.bottom == 1528, "the strip above a visible taskbar");
    // The taskbar space could not be released: only the part above it is added.
    strip = dockReservation({0, 1528, 2560, 1528}, 1600, 101, 12, 6);
    require(strip.top == 1481 && strip.bottom == 1528, "strip above a hidden but still reserved taskbar");
    strip = dockReservation({0, 1400, 2560, 1400}, 1600, 101, 12, 6);
    require(strip.top == strip.bottom, "nothing to reserve must give an empty strip");
}

void checkDismissal() {
    require(!dockPeekExpired(1149,1000,0), "brief pointer movement must not dismiss the Dock");
    require(dockPeekExpired(1150,1000,0), "an ordinary peek should dismiss after 150 ms");
    require(!dockPeekExpired(5199,1000,5200), "an explicitly opened Dock keeps its available hold time");
    require(dockPeekExpired(5200,1000,5200), "a peek should dismiss after the explicit hold expires");
}
}

int main() {
    checkStates();
    checkWishes();
    checkSettling();
    checkGeometry();
    checkPreviewInteraction();
    checkPreviewLayout();
    checkDismissal();
    return failures ? 1 : 0;
}
