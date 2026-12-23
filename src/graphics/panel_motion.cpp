#include "graphics/panel_motion.h"

#include <cmath>

namespace dx::ui {

int panelDuration(bool opening, bool changingTab, double fromOpacity, double toOpacity) {
    // A tab change leaves and arrives, 200 ms in all.
    const int full = opening ? (changingTab ? motion::hover : motion::open) : (changingTab ? motion::press : motion::close);
    const double range = std::abs(toOpacity - fromOpacity);
    return std::max(45, static_cast<int>(std::lround(full * range)));
}

PanelPose samplePanel(const PanelPose& from, const PanelPose& to, double progress) {
    const double t = std::clamp(progress, 0.0, 1.0);
    const bool opening = to.opacity > from.opacity, page = to.opacity == from.opacity;
    const double eased = opening ? ease(t) : std::lerp(t, t * t, .45);
    // Delay text on a fresh entrance. A reversal resumes its fade from the current opacity.
    const bool entering = from.opacity <= panelEntranceOpacity && from.content == 0;
    const double ink = page ? ease(t) : opening ? ease(entering ? (t - .35) / .65 : t) : std::min(1.0, t / .4);
    PanelPose pose{std::lerp(from.opacity, to.opacity, eased), std::lerp(from.offset, to.offset, eased),
        std::lerp(from.contentOffset, to.contentOffset, eased), std::lerp(from.content, to.content, ink)};
    if (t < 1 && !page) pose.opacity = std::clamp(pose.opacity, 1.0 / 255, 254.0 / 255);
    return pose;
}

}
