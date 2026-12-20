#include "graphics/panel_motion.h"

#include <cmath>

namespace dx::ui {

int panelDuration(bool opening, bool changingTab, double fromOpacity, double toOpacity) {
    const int full = opening ? (changingTab ? 100 : 170) : (changingTab ? 72 : 112);
    const double range = std::abs(toOpacity - fromOpacity);
    return std::max(45, static_cast<int>(std::lround(full * range)));
}

PanelPose samplePanel(const PanelPose& from, const PanelPose& to, double progress) {
    const double t = std::clamp(progress, 0.0, 1.0);
    const bool opening = to.opacity > from.opacity;
    const double eased = std::lerp(t, opening ? ease(t) : t * t, .45);
    PanelPose pose{std::lerp(from.opacity, to.opacity, eased), std::lerp(from.offset, to.offset, eased),
        std::lerp(from.contentOffset, to.contentOffset, eased)};
    if (t < 1) pose.opacity = std::clamp(pose.opacity, 1.0 / 255, 254.0 / 255);
    return pose;
}

}
