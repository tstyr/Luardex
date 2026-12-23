#pragma once

#include "graphics/motion.h"

namespace dx::ui {

// Where a dropdown panel is while it opens, closes or changes tab. opacity is the material's and
// content is that of the text and icons over it, which arrive after the material and leave before it.
// Offsets are in DIP.
struct PanelPose {
    double opacity{}, offset{}, contentOffset{}, content{};
};

constexpr PanelPose panelTarget(bool opening, bool changingTab) {
    return {opening ? 1.0 : 0.0, opening || changingTab ? 0.0 : -4.0, 0, opening ? 1.0 : 0.0};
}

// Begin just above the final position, with the controls at rest within the material.
inline constexpr double panelEntranceOpacity = 1.0 / 255;
constexpr PanelPose panelEntrance(bool changingTab) {
    return {panelEntranceOpacity, changingTab ? 0.0 : -6.0, 0.0, 0.0};
}

// Another page of the same panel: the material stays and only the content comes in.
constexpr PanelPose pageEntrance() {
    return {1.0, 0.0, 0.0, 0.0};
}
inline constexpr int pageDuration = motion::change;

// A request for the pose already being approached leaves the movement as it is.
constexpr bool samePanelTarget(const PanelPose& a, const PanelPose& b) {
    return a.opacity == b.opacity && a.offset == b.offset;
}

// Milliseconds to go from one opacity to another, scaled by the distance left, so that turning back
// half way does not take as long as the whole movement.
int panelDuration(bool opening, bool changingTab, double fromOpacity, double toOpacity);

// The pose at a share of the movement, 0 to 1. Short of the end the opacity stays off 0 and 1, where
// the window would be hidden or would start taking input.
PanelPose samplePanel(const PanelPose& from, const PanelPose& to, double progress);

// What a request for a panel starts while another, or the same one, is shown.
enum class PanelTurn { none, reopen, close, leave, change };

template <class Id>
constexpr PanelTurn panelTurn(Id shown, Id next, Id closed, bool visible) {
    if (shown == next) return next == closed ? PanelTurn::none : PanelTurn::reopen;
    if (!visible) return PanelTurn::change;
    return next == closed ? PanelTurn::close : PanelTurn::leave;
}

// Whether the end of a movement is the moment to show another panel. It asks what was requested last,
// so a close that a newer request has overtaken never hides the panel now wanted.
template <class Id>
constexpr bool panelSwapDue(bool opening, Id shown, Id requested) {
    return !opening && shown != requested;
}

}
