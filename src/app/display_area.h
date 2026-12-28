#pragma once

#include "core/common.h"

namespace dx {
// A work-area notification may come before the corresponding display change. Keep the old pair of
// rectangles until display() takes both from the new monitor.
inline bool validWorkArea(const RECT& monitor, const RECT& work) {
    return !IsRectEmpty(&work) && work.left >= monitor.left && work.top >= monitor.top &&
        work.right <= monitor.right && work.bottom <= monitor.bottom;
}

inline void updateWorkArea(MONITORINFO& current, const MONITORINFO& latest) {
    if (EqualRect(&current.rcMonitor, &latest.rcMonitor) && validWorkArea(current.rcMonitor, latest.rcWork))
        current.rcWork = latest.rcWork;
}

// During a display switch GetMonitorInfo can fail, even at startup when there is no previous reading.
// The system metrics and SPI_GETWORKAREA both describe the primary display.
inline MONITORINFO primaryFallback(const MONITORINFO& previous, SIZE pixels, RECT work) {
    if (pixels.cx <= 0 || pixels.cy <= 0) return previous;
    const RECT bounds{0, 0, pixels.cx, pixels.cy};
    if (!validWorkArea(bounds, work)) {
        if (EqualRect(&bounds, &previous.rcMonitor) && validWorkArea(bounds, previous.rcWork)) return previous;
        work = bounds;
    }
    return {sizeof(MONITORINFO), bounds, work, MONITORINFOF_PRIMARY};
}
}
