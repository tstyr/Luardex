#pragma once
#include "core/common.h"
#include "graphics/capsule_motion.h"
#include <optional>
#include <vector>

// The Dock's presence and the work area held for it. Nothing here touches a window.
namespace dx {
// hidden: a full-screen app, a locked or sleeping session. collapsed: a window needs the space.
// peek: shown over windows for a moment (bottom edge, menu). expanded: shown and staying.
enum class DockState { hidden, collapsed, peek, expanded };
struct DockSituation { bool suppressed{}, alwaysShown{}, overlapped{}, forced{}, menuOpen{}; };
DockState dockState(const DockSituation& now);
constexpr bool dockVisible(DockState state) { return state==DockState::peek||state==DockState::expanded; }

// Whether the work area should hold room for the Dock. No answer while the Dock is hidden: the reservation
// stays as it is, so that a full-screen app never sees the work area change underneath it.
std::optional<bool> dockSpaceWanted(DockState state);
inline constexpr ULONGLONG dockDismissDelay=150;
// How long the pointer stays at the edge before the Dock comes back.
inline constexpr ULONGLONG dockEdgeHold=120;
// How often the pointer is looked at, for the edge that brings the Dock back and for a click outside a panel.
// While nobody moves it, a slower look is enough. A quick movement to the edge may be over before the next one;
// the time that the pointer has rested there since then counts, so that the Dock comes at most this much later.
inline constexpr UINT dockEdgePace = 60, dockEdgeRestPace = 250;
constexpr UINT dockEdgeInterval(bool watching,ULONGLONG idle) {
    return watching||idle<1000?dockEdgePace:dockEdgeRestPace;
}
constexpr bool dockPeekExpired(ULONGLONG now,ULONGLONG lastInteraction,ULONGLONG holdUntil) {
    return now>=holdUntil&&now-lastInteraction>=dockDismissDelay;
}

// The bottom indicator sits inside the Dock's lower margin, using the same screen edge.
constexpr RECT dockIndicatorRect(RECT monitor,LONG edge,int width,int height,int inset) {
    const LONG w=std::min<LONG>(width,monitor.right-monitor.left);
    const LONG x=monitor.left+(monitor.right-monitor.left-w)/2;
    const LONG bottom=edge-inset;
    return {x,bottom-height,x+w,bottom};
}

// Holds a change back until the wish has stayed the same for settleMs with nothing in progress, so that
// quick Dock toggling and window drags do not resize maximized windows again and again.
class SettledChange {
public:
    static constexpr ULONGLONG settleMs=350;
    // True when `wanted` should be applied now. While pending() the caller keeps asking.
    bool update(bool wanted,bool current,bool busy,ULONGLONG now);
    bool pending() const { return wish_.has_value(); }
    void reset() { wish_.reset(); }
private:
    std::optional<bool> wish_;
    ULONGLONG since_{};
};

// The edge the Dock stands on. Its own reservation does not move it: with the taskbar visible that
// reservation is part of the work area, and reading the work area would lift the Dock on top of it.
LONG dockBottomEdge(RECT monitor,RECT work,bool taskbarHidden,std::optional<LONG> reservedBottom);

// The strip to reserve, inside the one Windows offers: from a gap above the Dock down to the offer's bottom.
RECT dockReservation(RECT offered,LONG dockEdge,int height,int margin,int gap);

// Includes the vertical gap between a live preview and its Dock anchor.
bool dockPreviewContains(RECT preview, LONG anchorTop, POINT point);

// A preview that shrinks when one of its windows closes can end up beside the pointer. `held` is the area it had
// before; it keeps the preview open until the pointer reaches the new preview or leaves. Empty once released.
RECT dockPreviewHeld(RECT held, RECT preview, LONG anchorTop, POINT point);

// Whether a pointer that left its Dock icon at `from` is on a straight way up to the preview. A wide preview is
// reached across the neighboring icons, which must not take the preview over.
bool dockPreviewAhead(RECT preview, POINT from, POINT point);
// Such a pointer may rest this long on another icon before that icon counts as hovered.
inline constexpr ULONGLONG dockPreviewReachMs = 120;

// Where each Dock button starts when the apps are reordered, as a distance in slots from its new place
// (negative: it starts to the left). `origin[i]` is the old button index of new button i, or -1 for a button
// that did not exist. `oldOffsets` is how far each old button still was from its own place, so that a reorder
// during a slide continues from where the icons are drawn. Empty when no button has to move.
std::vector<double> dockSlideStart(const std::vector<int>& origin, const std::vector<double>& oldOffsets);

// While an app is dragged from button `source` to be dropped at `insertion`, the buttons in between make way:
// -1 slides a button one slot left, +1 one slot right, 0 leaves it. The dragged button itself follows the pointer.
constexpr int dockMakeWay(int button, int source, int insertion) {
    if (button == source) return 0;
    if (source < insertion && button > source && button <= insertion) return -1;
    if (insertion < source && button >= insertion && button < source) return 1;
    return 0;
}

// How much of the start distance is left after `elapsedMs` of a slide lasting `durationMs`.
double dockSlideRemaining(double elapsedMs, int durationMs);

struct DockPreviewLayout { SIZE card; RECT image; };
std::optional<DockPreviewLayout> dockPreviewLayout(SIZE natural, SIZE imageLimit, int minWidth,
                                                    int inset, int header);

// The captures of all windows of one app on one card. `cell` holds a window's title, close button and image.
struct DockPreviewCell { RECT cell, image; };
struct DockPreviewGrid { SIZE card; std::vector<DockPreviewCell> cells; };
// Even a one-pixel capture needs its title and margins. No later capture can be shown beyond this count.
size_t dockPreviewCapacity(SIZE limit, int minWidth, int inset, int header);
// Keep surviving windows in the order of the open preview, then append new windows in Z order.
void orderDockPreview(std::vector<HWND>& windows, const std::vector<HWND>& previous);
// One row while the captures stay readable, then centered rows. Has fewer cells than `naturals` when the
// smallest captures do not fit in `limit` either, and none when a source has no size. A single window gets
// the layout of dockPreviewLayout.
DockPreviewGrid dockPreviewGrid(const std::vector<SIZE>& naturals, SIZE imageLimit, SIZE limit, int minWidth,
                                int inset, int header);
}
