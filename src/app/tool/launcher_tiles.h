#pragma once
#include "core/common.h"

namespace dx::launcher {
// Full-screen tiles are repainted together. In the scrolling list Windows has
// already moved some children, so leave those in the right position alone.
template<class Bounds>
bool positionTiles(const std::vector<HWND>& tiles, size_t visible, HWND scrollingViewport, Bounds bounds) {
    if (tiles.empty()) return true;
    auto place = [&](HDWP batch) {
        bool ok = true;
        for (size_t slot = 0; slot < tiles.size(); ++slot) {
            const auto tile = tiles[slot];
            const bool show = slot < visible;
            const auto box = show ? bounds(slot) : RECT{0, 0, 1, 1};
            if (scrollingViewport || !show) {
                const bool shown = (GetWindowLongPtrW(tile, GWL_STYLE) & WS_VISIBLE) != 0;
                if (!show && !shown) continue;
                RECT placed{};
                if (show && shown && GetWindowRect(tile, &placed)) {
                    MapWindowPoints(nullptr, scrollingViewport, reinterpret_cast<POINT*>(&placed), 2);
                    if (EqualRect(&placed, &box)) continue;
                }
            }
            const UINT flags = SWP_NOACTIVATE | SWP_NOZORDER | (scrollingViewport ? 0 : SWP_NOREDRAW) |
                (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW);
            if (batch) {
                batch = DeferWindowPos(batch, tile, nullptr, box.left, box.top, width(box), height(box), flags);
                if (!batch) return false; // The whole batch was discarded, including earlier moves.
            } else if (!SetWindowPos(tile, nullptr, box.left, box.top, width(box), height(box), flags)) {
                ok = false; // Try the remaining tiles too.
            }
        }
        return batch ? EndDeferWindowPos(batch) != 0 : ok;
    };
    const auto batch = BeginDeferWindowPos(static_cast<int>(tiles.size()));
    return (batch && place(batch)) || place(nullptr);
}
}
