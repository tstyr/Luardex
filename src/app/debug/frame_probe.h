#pragma once

#include <algorithm>

namespace dx::debug {

// What the frames of one replay took, for the animation window of the debug menu. Times are in
// milliseconds of the real clock, whatever the replay speed.
struct FrameSummary {
    int frames{};
    double span{};          // From the first frame to the last.
    double meanInterval{};  // Between successive frames.
    double largestInterval{};
    double meanWork{};      // Inside the frame handler.
    double largestWork{};
    // How much later than the display's refresh the slowest frame came. 0 when every frame kept up.
    double largestDelay(double refreshHz) const {
        if (frames < 2 || refreshHz <= 0) return 0;
        return std::max(0.0, largestInterval - 1000.0 / refreshHz);
    }
};

// Records frames while armed. Several animation loops (the bar's frame clock, the Dock's timer and the
// tool window's fade) report to the same probe, so frames closer together than a millisecond are taken
// as one frame of different loops.
class FrameProbe {
public:
    void arm() { *this = {}; armed = true; }
    void disarm() { armed = false; }
    bool active() const { return armed; }

    void frame(double nowMs, double workMs) {
        if (!armed) return;
        if (summary.frames && nowMs - last < 1.0) {
            // Another loop in the same frame: its work counts towards this frame.
            currentWork += workMs;
            summary.largestWork = std::max(summary.largestWork, currentWork);
            totalWork += workMs;
            summary.meanWork = totalWork / summary.frames;
            return;
        }
        if (summary.frames) {
            const double interval = nowMs - last;
            totalInterval += interval;
            summary.largestInterval = std::max(summary.largestInterval, interval);
            summary.span = nowMs - first;
        } else first = nowMs;
        last = nowMs;
        ++summary.frames;
        currentWork = workMs;
        totalWork += workMs;
        summary.largestWork = std::max(summary.largestWork, workMs);
        summary.meanInterval = summary.frames > 1 ? totalInterval / (summary.frames - 1) : 0;
        summary.meanWork = totalWork / summary.frames;
    }

    const FrameSummary& result() const { return summary; }

private:
    FrameSummary summary{};
    double first{}, last{}, totalInterval{}, totalWork{}, currentWork{};
    bool armed{};
};

}
