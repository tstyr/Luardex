#include "app/dock/dock_space.h"
#include "app/dock/dock_pins.h"
#include "app/display_area.h"
#include "app/saved_apps.h"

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

void checkSavedApps() {
    using Change = SavedAppChange;
    std::vector<std::wstring> apps{L"a.exe", L"b.exe", L"c.exe"};
    const auto edit = [&](Change action) { return changeSavedApp(apps, L"B.exe", 3, action); };
    require(!edit(Change::add) && apps.size() == 3, "an existing pin cannot be added twice");
    require(!changeSavedApp(apps, L"d.exe", 3, Change::add), "the current limit applies at selection time");
    apps = {L"c.exe", L"a.exe"}; // The list has been replaced since the menu opened.
    require(!edit(Change::remove) && !edit(Change::earlier) && !edit(Change::later) &&
        apps == std::vector<std::wstring>{L"c.exe", L"a.exe"}, "a stale command cannot touch the replacement");
    require(edit(Change::add) && !edit(Change::later), "adding appends and the last app stays at the end");
    apps = {L"c.exe", L"b.exe", L"a.exe"};
    require(edit(Change::earlier) && apps.front() == L"b.exe" && !edit(Change::earlier),
        "an app that moved is found by path in the current list");
    require(edit(Change::later) && apps[1] == L"b.exe", "an app can still move right");
    apps = {L"b.exe", L"B.exe"};
    require(!edit(Change::add) && edit(Change::remove) && apps.empty(),
        "pins are case-insensitive and removing one also clears old duplicate entries");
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

void checkPreviewGrid() {
    const auto grid = [](const std::vector<SIZE>& naturals, SIZE limit) {
        return dockPreviewGrid(naturals, {250, 166}, limit, 126, 8, 36);
    };
    const auto inside = [](const DockPreviewGrid& value, SIZE limit) {
        const RECT card{0, 0, value.card.cx, value.card.cy};
        for (size_t i = 0; i < value.cells.size(); ++i) {
            const auto& [cell, image] = value.cells[i];
            RECT shared{};
            if (!UnionRect(&shared, &card, &cell) || !EqualRect(&shared, &card)) return false;
            if (image.left < cell.left + 8 || image.right > cell.right - 8 || image.top < cell.top + 36 ||
                image.bottom > cell.bottom - 8) return false;
            for (size_t j = i + 1; j < value.cells.size(); ++j)
                if (IntersectRect(&shared, &cell, &value.cells[j].cell)) return false;
        }
        return value.card.cx <= limit.cx && value.card.cy <= limit.cy;
    };
    const SIZE desktop{1902, 980}, wide{1920, 1080}, tall{600, 1000};

    for (const auto natural : {wide, tall, SIZE{1920, 540}}) {
        const auto one = grid({natural}, desktop);
        const auto layout = dockPreviewLayout(natural, {250, 166}, 126, 8, 36);
        require(one.cells.size() == 1 && one.card.cx == layout->card.cx && one.card.cy == layout->card.cy &&
            EqualRect(&one.cells[0].image, &layout->image), "one window keeps its layout");
    }
    const auto two = grid({wide, tall}, desktop);
    require(two.cells.size() == 2 && inside(two, desktop), "two windows are both shown");
    require(two.cells[0].cell.right == two.cells[1].cell.left && two.cells[0].cell.top == two.cells[1].cell.top &&
        two.cells[0].cell.bottom == two.cells[1].cell.bottom, "two windows share a row");
    require(two.card.cx == 266 + 126, "two windows keep the usual size");

    const auto shrunk = grid(std::vector<SIZE>(9, wide), desktop);
    require(shrunk.cells.size() == 9 && inside(shrunk, desktop), "a long row fits the screen");
    require(shrunk.cells.front().cell.top == shrunk.cells.back().cell.top, "a long row shrinks before it wraps");

    const auto rows = grid(std::vector<SIZE>(17, wide), desktop);
    require(rows.cells.size() == 17 && inside(rows, desktop), "many windows are all shown");
    require(rows.cells.back().cell.top > rows.cells.front().cell.top, "many windows wrap into rows");

    const SIZE narrow{300, 400};
    const auto capped = grid(std::vector<SIZE>(60, wide), narrow);
    require(capped.cells.size() == 8 && inside(capped, narrow),
        "a small screen shows the windows that fit");
    const auto taller = grid({wide, wide, wide, tall, wide}, {300, 200});
    require(taller.cells.size() == 3 && taller.card.cy == 200 && inside(taller, {300, 200}),
        "a taller capture that would overflow the second row leaves its first window in place");
    const auto wrapped = grid(std::vector<SIZE>(4, wide), {590, 400});
    require(wrapped.cells.size() == 4 && wrapped.card.cx == 532 && wrapped.cells.back().cell.top > 0,
        "two full-size rows win over one row shrunk below 60 percent");
    const auto crowded = grid(std::vector<SIZE>(100'000, wide), narrow);
    require(crowded.cells.size() == capped.cells.size() && inside(crowded, narrow),
        "a long tail of unshown windows does not change the preview");
    require(dockPreviewCapacity(narrow, 126, 8, 36) == 16 &&
        dockPreviewCapacity({126, 45}, 126, 8, 36) == 1 &&
        dockPreviewCapacity({125, 45}, 126, 8, 36) == 0 &&
        dockPreviewCapacity({300, -1}, 126, 8, 36) == 0,
        "the thumbnail budget includes each title and at least one pixel of image");
    for (const UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto p = [dpi](int units) { return dip(units, dpi); };
        const int inset = p(8), header = p(36), minWidth = p(126);
        const auto capacity = dockPreviewCapacity(narrow, minWidth, inset, header);
        const auto tiny = dockPreviewGrid(std::vector<SIZE>(capacity + 1, {1, 1}), {p(250), p(166)},
            narrow, minWidth, inset, header);
        require(tiny.cells.size() == capacity, "the budget still permits every one-pixel capture that fits");
    }
    require(grid({}, desktop).cells.empty() && grid({wide, {0, 100}}, desktop).cells.empty(),
        "no windows or invalid geometry has no layout");
}

void checkPreviewInteraction() {
    // Addresses are only identities; no window is created.
    int slots[5]{};
    const auto id = [&](int slot) { return reinterpret_cast<HWND>(&slots[slot]); };
    std::vector<HWND> windows{id(3), id(2), id(4), id(0)};
    orderDockPreview(windows, {id(0), id(1), id(2)});
    require(windows == std::vector<HWND>{id(0), id(2), id(3), id(4)},
        "the surviving windows keep their slots and new ones follow in Z order");
    orderDockPreview(windows, {});
    require(windows == std::vector<HWND>{id(0), id(2), id(3), id(4)},
        "opening a preview leaves the original order intact");
    const RECT preview{-600, 600, -330, 760};
    require(dockPreviewContains(preview, 780, {-470, 700}), "the preview itself keeps the Dock open");
    require(dockPreviewContains(preview, 780, {-450, 772}), "crossing the gap keeps the preview open");
    require(!dockPreviewContains(preview, 780, {-300, 772}), "beside the preview is outside the gap");
    require(!dockPreviewContains(preview, 780, {-450, 780}), "the gap ends where the Dock begins");
    require(!dockPreviewContains({}, 780, {0, 740}), "a missing preview has no interactive gap");

    const RECT wide{-765, 600, -165, 760};
    auto held = dockPreviewHeld(wide, preview, 780, {-200, 620});
    require(EqualRect(&held, &wide), "a preview that shrank away from the pointer stays open");
    held = dockPreviewHeld(wide, preview, 780, {-350, 620});
    require(IsRectEmpty(&held), "reaching the smaller preview releases the old area");
    held = dockPreviewHeld(wide, preview, 780, {-100, 620});
    require(IsRectEmpty(&held), "leaving the old area releases it");
    held = dockPreviewHeld({}, preview, 780, {-200, 620});
    require(IsRectEmpty(&held), "nothing is held unless the preview shrank");

    const POINT icon{-470, 810};
    require(dockPreviewAhead(preview, icon, {-420, 790}), "a slanted way up leads to the preview");
    require(dockPreviewAhead(preview, icon, {-470, 809}), "straight up leads to the preview");
    require(!dockPreviewAhead(preview, icon, {-400, 809}), "a move along the Dock leads past the preview");
    require(!dockPreviewAhead(preview, icon, {-420, 810}) && !dockPreviewAhead(preview, icon, {-460, 820}),
        "level and downward moves do not lead to the preview");
    require(!dockPreviewAhead({}, icon, {-470, 800}), "a missing preview is never ahead");
}

void checkDisplayChange() {
    const RECT primary{0, 0, 2560, 1600}, work{0, 81, 2560, 1528};
    MONITORINFO screen{sizeof(screen), primary, work, MONITORINFOF_PRIMARY};
    // The new monitor can be smaller, so checking that the work area fits in the old one is not sufficient.
    updateWorkArea(screen, {sizeof(screen), {0, 0, 1920, 1080}, {0, 54, 1920, 1032}, MONITORINFOF_PRIMARY});
    updateWorkArea(screen, {sizeof(screen), primary, {}, MONITORINFOF_PRIMARY});
    updateWorkArea(screen, {sizeof(screen), primary, {-1, 0, 2560, 1600}, MONITORINFOF_PRIMARY});
    require(EqualRect(&screen.rcWork, &work), "a partial or mismatched reading keeps the last work area");
    require(dockBottomEdge(screen.rcMonitor, screen.rcWork, false, std::nullopt) == 1528,
        "a failed refresh cannot send the Dock above the monitor");
    const RECT next{0, 81, 2560, 1430};
    updateWorkArea(screen, {sizeof(screen), primary, next, MONITORINFOF_PRIMARY});
    require(EqualRect(&screen.rcWork, &next), "an AppBar change on the same display is applied immediately");
    const auto same = primaryFallback(screen, {2560, 1600}, {});
    require(EqualRect(&same.rcWork, &next), "a missing system work area keeps a matching reading");
    const auto resized = primaryFallback(screen, {1920, 1080}, work);
    require(EqualRect(&resized.rcMonitor, &resized.rcWork) && resized.rcMonitor.bottom == 1080,
        "a stale work area cannot extend beyond a resized primary display");
    const auto startup = primaryFallback({}, {2560, 1600}, work);
    require(EqualRect(&startup.rcMonitor, &primary) && EqualRect(&startup.rcWork, &work),
        "the initial fallback respects the taskbar before the first monitor reading");
    MONITORINFO secondary{sizeof(secondary), {-1920, -1200, 0, -120}, {-1920, -1200, 0, -120}};
    const RECT above{-1920, -1200, 0, -180};
    updateWorkArea(secondary, {sizeof(secondary), secondary.rcMonitor, above});
    require(EqualRect(&secondary.rcWork, &above), "negative work-area coordinates are valid");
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
    require(dockEdgeInterval(false,999) == dockEdgePace && dockEdgeInterval(true,3600000) == dockEdgePace,
        "a hand on the pointer or something open needs the full pace");
    require(dockEdgeInterval(false,1000) == dockEdgeRestPace, "a pointer at rest should be looked at less often");
    require(!dockPeekExpired(1149,1000,0), "brief pointer movement must not dismiss the Dock");
    require(dockPeekExpired(1150,1000,0), "an ordinary peek should dismiss after 150 ms");
    require(!dockPeekExpired(5199,1000,5200), "an explicitly opened Dock keeps its available hold time");
    require(dockPeekExpired(5200,1000,5200), "a peek should dismiss after the explicit hold expires");
}

void checkSlide() {
    // Button 0 (the app list) never moves; apps B, C swap places: new order is A, C, B.
    const auto swap = dockSlideStart({0, 1, 3, 2}, {0, 0, 0, 0});
    require(swap.size() == 4, "a reorder yields one start per button");
    require(swap[0] == 0.0 && swap[1] == 0.0, "buttons that keep their place do not slide");
    require(swap[2] == 1.0, "a button moved left starts one slot to its right");
    require(swap[3] == -1.0, "a button moved right starts one slot to its left");
    // The last app jumps to the front: it starts two slots right, the others start one slot left.
    const auto toFront = dockSlideStart({0, 3, 1, 2}, {0, 0, 0, 0});
    require(toFront[1] == 2.0 && toFront[2] == -1.0 && toFront[3] == -1.0, "a jump to the front shifts the others");
    require(dockSlideStart({0, 1, 2}, {0, 0, 0}).empty(), "an unchanged order needs no slide");
    require(dockSlideStart({0, -1, 1}, {0, 0}).size() == 3 && dockSlideStart({0, -1, 1}, {0, 0})[1] == 0.0,
        "a new button does not slide");
    // A reorder during a slide continues from the drawn place: button 1 was still half a slot to the right.
    const auto resumed = dockSlideStart({0, 1, 2}, {0, 0.5, 0});
    require(resumed.size() == 3 && resumed[1] == 0.5, "a running slide is continued, not restarted");
    require(dockSlideRemaining(0, 220) == 1.0, "a slide starts at its full distance");
    require(dockSlideRemaining(220, 220) == 0.0 && dockSlideRemaining(900, 220) == 0.0, "a slide ends on its place");
    const auto half = dockSlideRemaining(110, 220);
    require(half > 0.0 && half < 0.5, "the slide eases out");
    require(dockSlideRemaining(5, 0) == 0.0, "no duration means no slide");
    // Dragging button 2 to slot 4 of 5 apps: buttons 3 and 4 move left, the rest stay.
    require(dockMakeWay(1, 2, 4) == 0 && dockMakeWay(2, 2, 4) == 0, "buttons before the dragged one stay");
    require(dockMakeWay(3, 2, 4) == -1 && dockMakeWay(4, 2, 4) == -1, "buttons passed on the way right move left");
    require(dockMakeWay(5, 2, 4) == 0, "buttons beyond the drop slot stay");
    // Dragging button 4 to slot 2: buttons 2 and 3 move right.
    require(dockMakeWay(2, 4, 2) == 1 && dockMakeWay(3, 4, 2) == 1, "buttons passed on the way left move right");
    require(dockMakeWay(1, 4, 2) == 0 && dockMakeWay(4, 4, 2) == 0 && dockMakeWay(5, 4, 2) == 0, "others stay");
    require(dockMakeWay(3, 3, 3) == 0 && dockMakeWay(2, 3, 3) == 0, "dropping in place moves nothing");
}

void checkVersionedPins() {
    require(compareDotVersion(L"1.0.9275", L"1.0.9274") > 0, "numeric patch comparison");
    require(compareDotVersion(L"1.10", L"1.2") > 0, "multi-digit minor comparison");
    require(compareDotVersion(L"1.2.0", L"1.2") == 0, "trailing zero equality");

    // Squirrel / Velopack app-<ver>
    const std::wstring sqOld = L"C:\\Apps\\Sample\\app-1.0.9274\\Sample.exe";
    const std::wstring sqNew = L"C:\\Apps\\Sample\\app-1.0.9275\\Sample.exe";
    require(matchUpdatedPin(sqOld, sqNew) == PinMatch::newerVersion, "Squirrel newer version matches");
    require(matchUpdatedPin(sqNew, sqOld) == PinMatch::sameFamily, "Squirrel older version is sameFamily");

    {
        std::vector<std::wstring> pins{sqOld};
        const auto moved = reconcileVersionedPins(pins, {sqNew}, [](const std::wstring&) { return false; });
        require(moved.size() == 1 && moved[0].from == sqOld && moved[0].to == sqNew && pins[0] == sqNew,
            "Squirrel pin migrates when old binary is gone");
    }
    {
        std::vector<std::wstring> pins{sqOld};
        const auto moved = reconcileVersionedPins(pins, {sqNew}, [](const std::wstring&) { return true; });
        require(moved.size() == 1 && pins[0] == sqNew,
            "Squirrel pin migrates to newer running version even when old still exists");
    }
    {
        std::vector<std::wstring> pins{sqNew};
        const auto moved = reconcileVersionedPins(pins, {sqOld}, [](const std::wstring&) { return true; });
        require(moved.empty() && pins[0] == sqNew,
            "older candidate does not migrate an existing newer pin");
    }

    // MSIX / WindowsApps
    const std::wstring msixOld = L"C:\\Program Files\\WindowsApps\\Contoso.App_1.24.0.0_x64__8wekyb3d8bbwe\\App.exe";
    const std::wstring msixNew = L"C:\\Program Files\\WindowsApps\\Contoso.App_1.25.0.0_x64__8wekyb3d8bbwe\\App.exe";
    const std::wstring msixNestedOld = L"C:\\Program Files\\WindowsApps\\Contoso.App_1.24.0.0_x64_split.scale-100_8wekyb3d8bbwe\\Sub\\App.exe";
    const std::wstring msixNestedNew = L"C:\\Program Files\\WindowsApps\\Contoso.App_1.25.0.0_arm64__8wekyb3d8bbwe\\Sub\\App.exe";
    require(matchUpdatedPin(msixOld, msixNew) == PinMatch::newerVersion, "MSIX update matches");
    require(matchUpdatedPin(msixNestedOld, msixNestedNew) == PinMatch::newerVersion,
        "MSIX nested path with resourceId and arch change matches");
    require(matchUpdatedPin(msixOld,
        L"C:\\Program Files\\WindowsApps\\Other.App_1.25.0.0_x64__8wekyb3d8bbwe\\App.exe") == PinMatch::none,
        "different MSIX name does not match");
    require(matchUpdatedPin(msixOld,
        L"C:\\Program Files\\WindowsApps\\Contoso.App_1.25.0.0_x64__9otherpubid12\\App.exe") == PinMatch::none,
        "different MSIX publisherId does not match");

    // Pure dotted version directories
    const std::wstring verOld = L"C:\\Apps\\Sample\\versions\\0.1.2\\App.exe";
    const std::wstring verNew = L"C:\\Apps\\Sample\\versions\\0.1.10\\App.exe";
    require(matchUpdatedPin(verOld, verNew) == PinMatch::newerVersion, "pure semver compares numerically");

    // Opaque version-<tag> directories
    const std::wstring tagOld = L"C:\\Apps\\Sample\\Versions\\version-abc\\App.exe";
    const std::wstring tagNew = L"C:\\Apps\\Sample\\Versions\\version-def\\App.exe";
    require(matchUpdatedPin(tagOld, tagNew) == PinMatch::sameFamily, "opaque version tag matches as sameFamily");
    {
        std::vector<std::wstring> pins{tagOld};
        require(reconcileVersionedPins(pins, {tagNew}, [](const std::wstring&) { return true; }).empty(),
            "opaque version tag waits until old binary is gone");
        const auto moved = reconcileVersionedPins(pins, {tagNew}, [](const std::wstring&) { return false; });
        require(moved.size() == 1 && pins[0] == tagNew,
            "opaque version tag migrates once old binary is gone");
    }

    // Negative cases: unrelated sibling dirs, different filename, running old pin, duplicate pin
    require(matchUpdatedPin(L"C:\\Apps\\AppA\\bin\\run.exe", L"C:\\Apps\\AppB\\bin\\run.exe") == PinMatch::none,
        "unrelated sibling directories never match");
    require(matchUpdatedPin(sqOld, L"C:\\Apps\\Sample\\app-1.0.9275\\Other.exe") == PinMatch::none,
        "different executable filename never matches");
    {
        std::vector<std::wstring> pins{sqOld};
        require(reconcileVersionedPins(pins, {sqOld, sqNew}, [](const std::wstring&) { return false; }).empty(),
            "running old pin is not migrated");
    }
    {
        std::vector<std::wstring> pins{sqOld, sqNew};
        require(reconcileVersionedPins(pins, {sqNew}, [](const std::wstring&) { return false; }).empty() &&
            pins.size() == 2, "already-pinned target is not duplicated");
    }
}
}

int main() {
    checkSavedApps();
    checkStates();
    checkWishes();
    checkSettling();
    checkDisplayChange();
    checkGeometry();
    checkPreviewInteraction();
    checkPreviewLayout();
    checkPreviewGrid();
    checkDismissal();
    checkSlide();
    checkVersionedPins();
    return failures ? 1 : 0;
}
