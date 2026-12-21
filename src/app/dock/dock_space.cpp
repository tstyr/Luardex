#include "app/dock/dock_space.h"

#include <cmath>

namespace dx {
bool dockPreviewContains(RECT preview, LONG anchorTop, POINT point) {
    if (IsRectEmpty(&preview)) return false;
    preview.bottom = std::max(preview.bottom, anchorTop);
    return PtInRect(&preview, point) != FALSE;
}

std::optional<DockPreviewLayout> dockPreviewLayout(SIZE natural, SIZE imageLimit, int minWidth,
                                                    int inset, int header) {
    if (natural.cx <= 0 || natural.cy <= 0 || imageLimit.cx <= 0 || imageLimit.cy <= 0)
        return std::nullopt;
    const auto scale = std::min({1.0, static_cast<double>(imageLimit.cx) / natural.cx,
        static_cast<double>(imageLimit.cy) / natural.cy});
    const auto w = std::max(1L, static_cast<LONG>(std::lround(natural.cx * scale)));
    const auto h = std::max(1L, static_cast<LONG>(std::lround(natural.cy * scale)));
    const auto cardWidth = std::max<LONG>(minWidth, w + 2 * inset);
    const auto left = (cardWidth - w) / 2;
    return DockPreviewLayout{{cardWidth, header + h + inset}, {left, header, left + w, header + h}};
}

std::vector<double> dockSlideStart(const std::vector<int>& origin, const std::vector<double>& oldOffsets) {
    std::vector<double> start(origin.size(), 0.0);
    bool moving = false;
    for (size_t i = 0; i < origin.size(); ++i) {
        const int from = origin[i];
        if (from < 0) continue;
        const double drawn = from + (static_cast<size_t>(from) < oldOffsets.size() ? oldOffsets[from] : 0.0);
        start[i] = drawn - static_cast<double>(i);
        if (std::abs(start[i]) > 1e-3) moving = true;
        else start[i] = 0.0;
    }
    if (!moving) start.clear();
    return start;
}

double dockSlideRemaining(double elapsedMs, int durationMs) {
    if (durationMs <= 0) return 0.0;
    return 1.0 - ui::ease(elapsedMs / durationMs);
}

DockState dockState(const DockSituation& now) {
    if(now.suppressed)return DockState::hidden;
    if(now.alwaysShown||!now.overlapped)return DockState::expanded;
    return now.forced||now.menuOpen?DockState::peek:DockState::collapsed;
}

std::optional<bool> dockSpaceWanted(DockState state) {
    if(state==DockState::hidden)return std::nullopt;
    return state==DockState::expanded;
}

bool SettledChange::update(bool wanted,bool current,bool busy,ULONGLONG now) {
    if(wanted==current){reset();return false;}
    if(!wish_||*wish_!=wanted){wish_=wanted;since_=now;return false;}
    if(busy){since_=now;return false;}
    if(now-since_<settleMs)return false;
    reset();
    return true;
}

LONG dockBottomEdge(RECT monitor,RECT work,bool taskbarHidden,std::optional<LONG> reservedBottom) {
    if(taskbarHidden)return monitor.bottom;
    return reservedBottom?*reservedBottom:work.bottom;
}

RECT dockReservation(RECT offered,LONG dockEdge,int height,int margin,int gap) {
    const LONG top=dockEdge-margin-height-gap;
    return {offered.left,std::min(top,offered.bottom),offered.right,offered.bottom};
}
}
