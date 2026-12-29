#pragma once

#include "graphics/motion.h"

#include <algorithm>
#include <cmath>

namespace dx::launcher {

// Motion tokens of the launcher, in milliseconds at the default speed. Each eases out with ui::ease, except
// the hover and press levels, which are short enough to move at a steady pace.
inline constexpr double showMs = ui::motion::launcherOpen, hideMs = ui::motion::launcherClose;
inline constexpr double hoverMs = 120, pressMs = 75;
inline constexpr double contentMs = 130; // The old content fading over the new.
inline constexpr double scrollBarMs = 140;
inline constexpr unsigned scrollBarHoldMs = 900; // How long the scroll bar stays after the last use.

// Levels of a control: nothing, under the pointer, held down.
inline constexpr double restLevel = 0, hoverLevel = 1, pressLevel = 2;

// The level after elapsedMs on the way to target. One step between rest and hover takes hoverMs and one
// between hover and press takes pressMs. It depends on the time passed only, not on the number of frames,
// and a change of target turns back from where the level is.
inline double approach(double level, double target, double elapsedMs) {
    while (elapsedMs > 0 && level != target) {
        const bool up = target > level;
        const bool pressing = up ? level >= hoverLevel : level > hoverLevel;
        const double unit = pressing ? pressMs : hoverMs;
        const double edge = up ? (level < hoverLevel ? std::min(hoverLevel, target) : target)
                               : (level > hoverLevel ? std::max(hoverLevel, target) : target);
        const double need = std::abs(edge - level) * unit;
        if (elapsedMs >= need - 1e-9) {
            level = edge;
            elapsedMs -= need;
        } else {
            level += (up ? elapsedMs : -elapsedMs) / unit;
            elapsedMs = 0;
        }
    }
    return level;
}

// The visibility of the scroll bar, from 0 to 1, after elapsedMs on the way to target.
inline double fadeBar(double level, double target, double elapsedMs) {
    const double step = std::max(0.0, elapsedMs) / scrollBarMs;
    return target > level ? std::min(target, level + step) : std::max(target, level - step);
}
}
