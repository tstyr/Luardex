#pragma once
#include "core/common.h"
#include <optional>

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

struct DockPreviewLayout { SIZE card; RECT image; };
std::optional<DockPreviewLayout> dockPreviewLayout(SIZE natural, SIZE imageLimit, int minWidth,
                                                    int inset, int header);
}
