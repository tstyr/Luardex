// The animation window of the debug menu reports frame intervals, the largest delay and the work per frame.
#include "app/debug/frame_probe.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using dx::debug::FrameProbe;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
}

int main() {
    FrameProbe probe;
    probe.frame(0, 1);
    require(probe.result().frames == 0, "frames before arming are not recorded");

    probe.arm();
    for (int i = 0; i < 4; ++i) probe.frame(100 + i * 16.0, 2);
    probe.frame(100 + 3 * 16.0 + 40, 5); // One slow frame.
    const auto& steady = probe.result();
    require(steady.frames == 5, "every frame is counted");
    require(near(steady.span, 88), "the span runs from the first frame to the last");
    require(near(steady.largestInterval, 40), "the slowest interval is kept");
    require(near(steady.meanInterval, 22), "the mean interval is over the gaps between frames");
    require(near(steady.largestWork, 5) && near(steady.meanWork, 13.0 / 5), "work per frame is summarised");
    require(near(steady.largestDelay(60), 40 - 1000.0 / 60), "the delay is measured against the refresh");
    require(near(steady.largestDelay(30), 40 - 1000.0 / 30), "a slower display allows longer intervals");
    require(near(FrameProbe{}.result().largestDelay(60), 0), "no frames means no delay");

    probe.arm();
    probe.frame(10, 1);
    probe.frame(10.4, 2); // The Dock's timer in the same frame as the bar's clock.
    probe.frame(26, 1);
    require(probe.result().frames == 2, "loops reporting in the same frame make one frame");
    require(near(probe.result().largestWork, 3), "their work adds up");
    require(near(probe.result().meanWork, 2), "the mean work is per frame");

    probe.disarm();
    probe.frame(50, 1);
    require(probe.result().frames == 2 && !probe.active(), "a disarmed probe keeps its last result");
    std::puts("frame probe ok");
}
