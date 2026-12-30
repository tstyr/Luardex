#include "graphics/capsule_motion.h"
#include "graphics/capsule_trace.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace dx::ui;
constexpr int narrow=300;
constexpr int wide=446;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

void checkRefreshRate(int hz) {
    CapsuleMotion motion;
    motion.retarget(narrow, 245, true);
    require(!motion.active() && motion.currentWidth() == narrow, "first layout should be immediate");
    motion.retarget(wide, 245, true);
    require(motion.advance(0) && motion.currentWidth() == narrow, "start at the existing width");

    const double period = 1000.0 / hz;
    const auto lastFrame = static_cast<int>(std::ceil(245 / period));
    for (int frame = 1; frame <= lastFrame; ++frame) {
        const auto before = motion.currentWidth();
        require(motion.advance(frame * period), "must accept frames up to the terminal width");
        require(motion.currentWidth() >= before && motion.currentWidth() <= wide,
            "motion must be monotonic and bounded");
        require(motion.active() == (frame < lastFrame), "elapsed time must decide when motion ends");
    }
    require(motion.currentWidth() == wide && !motion.advance(500), "terminal width must stop further updates");
}

void checkRetargets() {
    CapsuleMotion motion;
    motion.retarget(narrow, 245, false);
    motion.retarget(wide, 245, true);
    motion.advance(40);
    const auto partial = motion.currentWidth();
    motion.advance(std::numeric_limits<double>::quiet_NaN());
    motion.advance(-100);
    motion.advance(20);
    require(motion.currentWidth() == partial, "invalid or out-of-order timestamps must not rewind");

    // Skip several frame deadlines and compare at the same elapsed time.
    motion.advance(110);
    CapsuleMotion reference;
    reference.retarget(narrow, 245, false);
    reference.retarget(wide, 245, true);
    reference.advance(110);
    require(motion.currentWidth() == reference.currentWidth(), "dropped frames must not change the sampled width");

    for (int toggle = 0; toggle < 24; ++toggle) {
        const auto prior = motion.currentWidth();
        const auto target = toggle % 2 == 0 ? narrow : wide;
        motion.retarget(target, toggle % 2 == 0 ? 194 : 245, true);
        motion.advance(0);
        require(motion.currentWidth() == prior, "rapid retargeting must preserve the last width");
        motion.advance(8);
        require((motion.currentWidth()-prior)*(target-prior) >= 0,
            "reversal must head towards the new target");
    }
    motion.advance(std::numeric_limits<double>::max());
    require(motion.currentWidth() == wide && !motion.active(), "large elapsed time must settle exactly");

    motion.retarget(narrow, 194, true);
    motion.advance(18);
    motion.retarget(narrow, 194, false);
    require(motion.currentWidth() == narrow && !motion.advance(20), "reduced motion must snap and stop");
    motion.retarget(wide, 0, true);
    require(!motion.active() && motion.currentWidth() == wide, "invalid duration must settle safely");
}

void checkTrace() {
    CapsuleTrace trace;
    require(!trace.beginFrame(0) && trace.finish(0, L"settled").empty(), "inactive trace must produce no data");
    trace.begin(1000);
    auto* first = trace.beginFrame(12.25);
    require(first && trace.currentFrame() == first, "paint must attach to the current sampled update");
    first->paintMs = 0.5;
    for (int frame = 1; frame < 256; ++frame) require(trace.beginFrame(frame + 12) != nullptr, "trace capacity");
    require(!trace.beginFrame(1000) && !trace.currentFrame(), "overflow must not overwrite recorded frames");
    const auto log = trace.finish(2200, L"retargeted");
    require(log.find(L"CapsuleTrace,start,1000\n") == 0 &&
        log.find(L"CapsuleTrace,frame,12.250,0.000,0.000,0.500") != std::wstring::npos &&
        log.ends_with(L"CapsuleTrace,end,2200,retargeted,257,256"), "bounded trace output and sample count");
    require(trace.finish(2300, L"settled").empty(), "finished trace must not emit twice");
    trace.begin(2400);
    trace.beginFrame(9);
    require(trace.finish(2500, L"settled", L"dropdown").ends_with(L"settled,1,1,dropdown"),
        "surface name identifies dropdown samples");
}

void checkSmooth120HzAndRebaseline() {
    CapsuleMotion motion;
    motion.retarget(narrow, 245, false);
    motion.retarget(narrow + 1, 245, true);
    const double period = 1000.0 / 120.0;
    for (int frame = 0; frame < 40 && motion.active(); ++frame) {
        const int before = motion.currentWidth();
        require(motion.advance(frame * period), "1px transition should advance at 120 Hz");
        const int after = motion.currentWidth();
        require(after >= before && after <= narrow + 1, "1px parity transition must remain monotonic and bounded");
    }
    require(!motion.active() && motion.currentWidth() == narrow + 1, "1px transition must settle cleanly");

    CapsuleTrace trace;
    trace.begin(1000);
    // Simulate re-baselining before the first frame is recorded.
    trace.begin(1154);
    auto* first = trace.beginFrame(period);
    require(first != nullptr && std::abs(first->elapsedMs - period) < 1e-9,
        "re-baselined trace should record clean initial elapsed time");
    const auto report = trace.finish(1400, L"settled", L"bar");
    require(report.find(L"CapsuleTrace,start,1154\n") == 0 &&
        report.find(L"CapsuleTrace,frame,8.333,0.000,0.000,0.000\n") != std::wstring::npos &&
        report.ends_with(L"CapsuleTrace,end,1400,settled,1,1,bar"),
        "re-baselined trace should emit only the fresh sequence");
    require(trace.finish(1401, L"settled", L"bar").empty(), "re-baselined trace must not emit twice");
}
}

int main() {
    for (const int hz : {60, 120, 144, 240}) checkRefreshRate(hz);
    checkRetargets();
    checkTrace();
    checkSmooth120HzAndRebaseline();
}
