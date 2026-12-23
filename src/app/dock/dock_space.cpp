#include "app/dock/dock_space.h"

#include <cmath>

namespace dx {
bool dockPreviewContains(RECT preview, LONG anchorTop, POINT point) {
    if (IsRectEmpty(&preview)) return false;
    preview.bottom = std::max(preview.bottom, anchorTop);
    return PtInRect(&preview, point) != FALSE;
}

RECT dockPreviewHeld(RECT held, RECT preview, LONG anchorTop, POINT point) {
    if (dockPreviewContains(preview, anchorTop, point) || !dockPreviewContains(held, anchorTop, point)) return {};
    return held;
}

bool dockPreviewAhead(RECT preview, POINT from, POINT point) {
    if (IsRectEmpty(&preview) || point.y >= from.y || point.y < preview.bottom) return false;
    const double reach = static_cast<double>(from.y - preview.bottom) / (from.y - point.y);
    const double x = from.x + (point.x - from.x) * reach;
    return x >= preview.left && x < preview.right;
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

namespace {
struct PreviewRow { size_t first{}, count{}; LONG width{}, height{}; };

DockPreviewGrid arrangePreviews(const std::vector<SIZE>& naturals, SIZE imageLimit, LONG maxWidth, int minWidth,
                                int inset, int header) {
    std::vector<DockPreviewLayout> single;
    std::vector<PreviewRow> rows;
    for (const auto natural : naturals) {
        const auto layout = dockPreviewLayout(natural, imageLimit, minWidth, inset, header);
        if (!layout) return {};
        if (rows.empty() || rows.back().width + layout->card.cx > maxWidth) rows.push_back({single.size()});
        auto& row = rows.back();
        ++row.count;
        row.width += layout->card.cx;
        row.height = std::max(row.height, layout->card.cy);
        single.push_back(*layout);
    }
    DockPreviewGrid grid{};
    for (const auto& row : rows) grid.card.cx = std::max(grid.card.cx, row.width);
    for (const auto& row : rows) {
        LONG x = (grid.card.cx - row.width) / 2;
        for (size_t i = row.first; i < row.first + row.count; ++i) {
            const auto& [card, image] = single[i];
            // A shallow capture stands in the middle of the space below its title.
            const LONG y = grid.card.cy + (row.height - card.cy) / 2;
            grid.cells.push_back({{x, grid.card.cy, x + card.cx, grid.card.cy + row.height},
                {x + image.left, y + image.top, x + image.right, y + image.bottom}});
            x += card.cx;
        }
        grid.card.cy += row.height;
    }
    return grid;
}
}

DockPreviewGrid dockPreviewGrid(const std::vector<SIZE>& naturals, SIZE imageLimit, SIZE limit, int minWidth,
                                int inset, int header) {
    if (std::any_of(naturals.begin(), naturals.end(), [](SIZE size) { return size.cx <= 0 || size.cy <= 0; }))
        return {};
    constexpr int smallestInRow = 60, smallest = 40; // Percent of the usual size.
    const auto arrange = [&](const std::vector<SIZE>& sources, int percent) {
        return arrangePreviews(sources, {imageLimit.cx * percent / 100, imageLimit.cy * percent / 100},
            limit.cx, minWidth, inset, header);
    };
    const auto fits = [&](const DockPreviewGrid& grid) {
        return !grid.cells.empty() && grid.card.cx <= limit.cx && grid.card.cy <= limit.cy;
    };
    for (int percent = 100; percent >= smallestInRow; percent -= 10) {
        auto grid = arrange(naturals, percent);
        if (fits(grid) && grid.cells.front().cell.top == grid.cells.back().cell.top) return grid;
    }
    for (int percent = 100; percent >= smallest; percent -= 10) {
        auto grid = arrange(naturals, percent);
        if (fits(grid)) return grid;
    }
    for (auto shown = naturals; !shown.empty(); shown.pop_back()) {
        auto grid = arrange(shown, smallest);
        if (fits(grid)) return grid;
    }
    return {};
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
