#include "graphics/panel_motion.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace dx::ui;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

bool about(double a, double b) { return std::abs(a - b) < 1e-9; }

enum class Id { closed, media, control };

// The decisions App makes around the pose: setPanel, startDropdown and the end of animateDropdown.
struct Dropdown {
    Id shown{Id::closed}, requested{Id::closed};
    PanelPose pose, from, to;
    int duration{};
    double elapsed{};
    bool running{}, visible{}, animate{true};

    void present(PanelPose next) {
        pose = next;
        visible = pose.opacity > 0;
    }
    void change() {
        shown = requested;
        if (shown != Id::closed) start(true, false);
    }
    void start(bool opening, bool changingTab) {
        const auto target = panelTarget(opening, changingTab);
        if (animate && running && samePanelTarget(to, target)) return;
        if (!animate || pose.opacity == target.opacity) {
            running = false;
            present(target);
            if (panelSwapDue(opening, shown, requested)) change();
            return;
        }
        if (opening && !visible) present(panelEntrance(changingTab));
        from = pose;
        to = target;
        duration = panelDuration(opening, changingTab, pose.opacity, target.opacity);
        elapsed = 0;
        running = true;
    }
    void request(Id next) {
        if (next == requested) return;
        requested = next;
        switch (panelTurn(shown, next, Id::closed, visible)) {
        case PanelTurn::reopen: start(true, false); break;
        case PanelTurn::close: start(false, false); break;
        case PanelTurn::leave: start(false, true); break;
        case PanelTurn::change: change(); break;
        case PanelTurn::none: break;
        }
    }
    void advance(double milliseconds) {
        if (!running) return;
        elapsed += milliseconds;
        const bool opening = to.opacity > from.opacity;
        const auto t = elapsed / duration;
        present(samplePanel(from, to, t));
        if (t < 1) return;
        running = false;
        if (panelSwapDue(opening, shown, requested)) change();
    }
    void settle() {
        for (int frame = 0; frame < 200 && running; ++frame) advance(8);
        require(!running, "every movement ends");
    }
};

void checkCurve() {
    const PanelPose start{0, -6, 8}, open{1, 0, 0, 1}, away{0, -4, 0};
    auto pose = samplePanel(start, open, .5);
    require(about(pose.opacity, .875) && about(pose.offset, -.75) && about(pose.contentOffset, 1),
        "opening decelerates");
    require(panelEntrance(false).offset == -6 && panelEntrance(true).offset == 0 &&
        panelEntrance(false).contentOffset == 0 && panelEntrance(true).contentOffset == 0,
        "material and content enter as one surface");
    pose = samplePanel(open, away, .5);
    require(about(pose.opacity, .6125) && about(pose.offset, -1.55), "closing accelerates");
    pose = samplePanel(start, open, 1);
    require(pose.opacity == 1 && pose.offset == 0 && pose.contentOffset == 0, "ends exactly on the target");
    pose = samplePanel(open, away, 40);
    require(pose.opacity == 0 && pose.offset == -4, "a late frame ends on the target");
    // Another page of a panel: only the content comes in, and the panel takes input all the time.
    for (const double t : {0.0, .3, .7, 1.0}) {
        const auto page = samplePanel(pageEntrance(), panelTarget(true, false), t);
        require(page.opacity == 1 && page.offset == 0 && page.content >= 0 && page.content <= 1, "the material stays");
    }
    require(samplePanel(pageEntrance(), panelTarget(true, false), .5).content > .5, "a page arrives quickly");
    require(samplePanel(pageEntrance(), panelTarget(true, false), 1).content == 1, "and wholly");
    require(samplePanel(start, open, 0).opacity == 1.0 / 255, "not hidden before the end");
    require(samplePanel(open, away, 0).opacity == 254.0 / 255, "no input before the end");
    require(samplePanel(start, open, -3).offset == -6, "time before the start stays at the start");
}

void checkContent() {
    const PanelPose start{0, -6, 8}, open{1, 0, 0, 1}, away{0, -4, 0};
    require(samplePanel(start, open, .3).content == 0, "the material arrives first");
    require(about(samplePanel(start, open, .5).content, 1197.0 / 2197), "then the content fades in");
    require(samplePanel(start, open, 1).content == 1, "and ends opaque");
    require(about(samplePanel(open, away, .2).content, .5), "the content leaves first");
    const auto folding = samplePanel(open, away, .4);
    require(folding.content == 0 && folding.opacity > .5, "gone while the material is still there");
    require(samplePanel(folding, open, .1).content > folding.content,
        "reopening a visible surface starts the content fade immediately");
}

void checkDurations() {
    require(panelDuration(true, false, 0, 1) == 240 && panelDuration(false, false, 1, 0) == 170, "open and close");
    require(panelDuration(true, true, 0, 1) == 120 && panelDuration(false, true, 1, 0) == 80, "tab change");
    require(panelDuration(true, false, .5, 1) == 120 && panelDuration(false, false, .5, 0) == 85,
        "the remaining distance sets the time");
    require(panelDuration(true, false, .99, 1) == 45, "never shorter than the floor");
}

void checkTurns() {
    require(panelTurn(Id::closed, Id::media, Id::closed, false) == PanelTurn::change, "open from closed");
    require(panelTurn(Id::media, Id::media, Id::closed, true) == PanelTurn::reopen, "back to the shown panel");
    require(panelTurn(Id::media, Id::closed, Id::closed, true) == PanelTurn::close, "close");
    require(panelTurn(Id::media, Id::control, Id::closed, true) == PanelTurn::leave, "leave for another");
    require(panelTurn(Id::closed, Id::closed, Id::closed, false) == PanelTurn::none, "nothing to do");
    require(!panelSwapDue(true, Id::media, Id::control) && !panelSwapDue(false, Id::media, Id::media),
        "no swap while opening or when the shown panel is wanted");
}

void checkReversal() {
    Dropdown d;
    d.request(Id::media);
    d.advance(60);
    const auto partial = d.pose;
    require(partial.opacity > 0 && partial.opacity < 1, "opening is under way");
    d.request(Id::closed);
    require(d.from.opacity == partial.opacity && d.from.offset == partial.offset, "turns from where it is");
    require(d.duration == panelDuration(false, false, partial.opacity, 0), "for the distance left");
    d.advance(20);
    require(d.pose.opacity < partial.opacity, "heads back at once");
    const auto back = d.pose;
    d.request(Id::media);
    require(d.shown == Id::media && d.from.opacity == back.opacity && d.from.content == back.content,
        "both layers reopen from their current opacity");
    while (d.running) {
        d.advance(8);
        require(d.pose.opacity > 0, "reopening never passes through hidden");
    }
    require(d.pose.opacity == 1 && d.pose.content == 1 && d.visible, "ends open");
}

void checkRepeatedTarget() {
    Dropdown d;
    d.request(Id::media);
    d.advance(30);
    const auto elapsed = d.elapsed;
    const auto duration = d.duration;
    d.start(true, false);
    require(d.elapsed == elapsed && d.duration == duration, "the same target does not restart");
}

void checkSwitching() {
    Dropdown d;
    d.request(Id::media);
    d.settle();
    d.request(Id::control);
    require(d.shown == Id::media, "the old panel leaves first");
    d.settle();
    require(d.shown == Id::control && d.pose.opacity == 1, "the new panel arrives");

    d.request(Id::media);
    d.advance(16);
    d.request(Id::closed);
    d.settle();
    require(d.shown == Id::closed && !d.visible && d.pose.content == 0, "a close overtakes a switch");

    d.request(Id::media);
    d.settle();
    d.request(Id::closed);
    d.advance(16);
    d.request(Id::control);
    d.settle();
    require(d.shown == Id::control && d.visible, "an overtaken close does not hide the new panel");
}

void checkRapidToggling() {
    Dropdown d;
    const Id ids[]{Id::media, Id::control, Id::closed};
    for (int step = 0; step < 300; ++step) {
        d.request(ids[(step * 7 + step / 3) % 3]);
        d.advance(step % 5 * 8);
    }
    const auto last = d.requested;
    d.settle();
    require(d.shown == last && d.visible == (last != Id::closed), "settles on the last request");
    require(d.pose.content == (last != Id::closed ? 1 : 0), "with its content to match");
}

void checkWithoutMotion() {
    Dropdown d;
    d.animate = false;
    d.request(Id::media);
    require(!d.running && d.pose.opacity == 1 && d.pose.offset == 0, "opens at once");
    d.request(Id::control);
    require(!d.running && d.shown == Id::control && d.visible, "switches at once");
    d.request(Id::closed);
    require(!d.running && d.shown == Id::closed && !d.visible, "closes at once");
}

void checkInterruptedSwitch() {
    Dropdown d;
    d.request(Id::media);
    d.advance(60);
    require(d.shown == Id::media && d.pose.opacity > 0 && d.pose.opacity < 1, "first panel is mid-open");
    d.request(Id::control);
    require(d.shown == Id::media && d.to.opacity == 0 && d.to.offset == 0, "interrupted switch leaves without sliding");
    while (d.running && d.shown == Id::media) d.advance(8);
    require(d.shown == Id::control && d.running && d.elapsed == 0 && d.pose.opacity == 1.0 / 255 &&
        d.pose.offset == panelEntrance(false).offset,
        "after swap the new panel starts fresh with a zero elapsed timer");
    d.settle();
    require(d.shown == Id::control && d.pose.opacity == 1 && d.pose.content == 1, "new panel settles open");

    d.request(Id::media);
    d.advance(16);
    const auto leaving = d.pose;
    require(d.shown == Id::control && leaving.opacity > 0 && leaving.content < 1, "leaving panel is mid-fade");
    d.request(Id::control);
    require(d.shown == Id::control && d.from.opacity == leaving.opacity && d.from.content == leaving.content,
        "switching back mid-leave reverses from current opacity and content");
    while (d.running) {
        d.advance(8);
        require(d.visible && d.pose.opacity > 0, "reversal never hides the panel");
    }
    require(d.shown == Id::control && d.pose.opacity == 1 && d.pose.content == 1, "reversal settles open");
}
}

int main() {
    checkCurve();
    checkContent();
    checkDurations();
    checkTurns();
    checkReversal();
    checkRepeatedTarget();
    checkSwitching();
    checkRapidToggling();
    checkWithoutMotion();
    checkInterruptedSwitch();
}
