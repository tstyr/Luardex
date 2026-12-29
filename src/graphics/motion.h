#pragma once

#include "graphics/capsule_motion.h"

#include <algorithm>
#include <chrono>
#include <cmath>

// How long things take to move, in milliseconds at the normal speed, and the shapes of the movement. Every
// surface takes its times from here, so that the same kind of change feels the same wherever it happens.
// What is used often is short; what covers more of the screen gets more time; leaving is quicker than arriving.
namespace dx::ui::motion {

inline constexpr int press = 80;    // A control answers the button of the mouse.
inline constexpr int hover = 120;   // The plate under the pointer, a tooltip, a focus.
inline constexpr int change = 160;  // A switch, the choice in a row, another page of the same surface.
inline constexpr int morph = 220;   // A surface that changes its size.
inline constexpr int open = 240;    // A surface arrives.
inline constexpr int close = 170;   // And leaves.
inline constexpr int launcherOpen = 190, launcherClose = 140; // The windowed launcher and search.
inline constexpr int show = 480;    // The full screen launcher arrives, row by row.
inline constexpr int showRow = 28;  // Each row of it starts that much after the one above.
inline constexpr int stage = 320;   // Something on the whole screen changes: a folder in the launcher.
inline constexpr int stageOut = 200;

// How far a surface travels while it arrives, in DIP, and the scale it starts from. Small, so that the eye
// follows the content and not the frame.
inline constexpr int rise = 8;
inline constexpr double windowScale = .97, folderScale = .86;
// The icons of the full screen launcher come up from this far below, and sink back by less.
inline constexpr int showRise = 144, showSink = 56;

// Decelerates for longer than ease(), for movements that cover the screen.
constexpr double settle(double progress) {
    const double left = 1.0 - std::clamp(progress, 0.0, 1.0);
    return 1.0 - left * left * left * left;
}

// How far one of `count` rows is on its way when the whole movement is at `progress`. The rows start one after
// the other, `delay` apart as a share of the whole, take the same time and end with the movement.
constexpr double rowProgress(double progress, int row, int count, double delay) {
    const double waits = delay * std::max(0, count - 1), own = std::max(.05, 1.0 - waits);
    return std::clamp((progress - delay * row) / own, 0.0, 1.0);
}

// How long a movement has been seen for, in milliseconds. One frame moves it on by a frame of a 30 Hz display at
// the most: where the program was busy for longer, as with painting the first picture of what arrives, the
// movement waits. It would otherwise begin with a jump over the part in which it is fastest. All waiting
// together has an end as well, so that a slow computer does not draw the movement out.
inline constexpr double longestStep = 34, longestWait = 150;

class Clock {
public:
    using Time = std::chrono::steady_clock::time_point;
    void start(Time now) { last_ = now; seen_ = waited_ = 0; }
    // What this frame adds. Asked once a frame, here or through age().
    double step(Time now) {
        const double passed = std::max(0.0, std::chrono::duration<double, std::milli>(now - last_).count());
        const double wait = std::clamp(passed - longestStep, 0.0, longestWait - waited_);
        last_ = now;
        waited_ += wait;
        seen_ += passed - wait;
        return passed - wait;
    }
    double age(Time now) { step(now); return seen_; }

private:
    Time last_{};
    double seen_{}, waited_{};
};

// Moves a value like a critically damped spring: it never passes the target. The target can change on the way
// without a jump in place, so that a movement can be taken over at any time. The speed goes on as well, unless
// it is so high that the value would pass the target: then it is cut to what just arrives there.
struct Spring {
    double position{}, velocity{}; // In units, and units per millisecond.
    bool active{};

    void rest(double at) { *this = {at}; }
    // Lets go of something that was held at `from` and moved at `speed`.
    void release(double from, double speed) { *this = {from, speed, true}; }
    // rate is per millisecond: after 7 / rate milliseconds 99% of the way is done. within: how near is there.
    // A value that is not a number (a speed over no time) ends the movement at the target.
    double advance(double target, double elapsedMs, double rate, double within = .5) {
        if (!std::isfinite(target)) { rest(std::isfinite(position) ? position : 0); return position; }
        if (!std::isfinite(position) || !std::isfinite(velocity)) { rest(target); return position; }
        const double time = std::min(std::max(0.0, elapsedMs), 10'000.), left = std::exp(-rate * time);
        const double distance = position - target;
        if (distance * (velocity + rate * distance) <= 0) velocity = -rate * distance;
        const double pull = (velocity + rate * distance) * time;
        position = target + (distance + pull) * left;
        velocity = (velocity - rate * pull) * left;
        if (std::abs(position - target) < within && std::abs(velocity) < within * rate) rest(target);
        else active = true;
        return position;
    }
};
inline constexpr double pageRate = .022; // A page of the launcher looks still after about 0.3 seconds and is after 0.5.

// The way beyond an end, for a page that is dragged past it: it follows less and less, up to half of `extent`.
inline double beyond(double distance, double extent) {
    if (extent <= 0) return 0;
    const double limit = extent * .5, past = std::abs(distance);
    return std::copysign(limit * (1 - 1 / (past / limit * .55 + 1)), distance);
}
}
