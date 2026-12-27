#include "../../samples/plugins/stopwatch/stopwatch.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace std::chrono_literals;
using stopwatch::Stopwatch;
using stopwatch::timeText;

void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "stopwatch: %s\n", message);
    std::exit(1);
}
}

int main() {
    Stopwatch timer;
    const Stopwatch::Time origin{};
    require(!timer.hasRun() && !timer.running() && timer.elapsed(origin) == 0s, "starts idle");
    require(!timer.recordLap(origin), "an idle timer has no lap to record");

    timer.start(origin + 1s);
    timer.start(origin + 2s);
    require(timer.elapsed(origin + 3s) == 2s, "starting twice keeps the original start");
    require(timer.recordLap(origin + 4500ms), "a running timer records a lap");
    require(timer.laps().front().number == 1 && timer.laps().front().split == 3500ms, "first lap starts at zero");
    timer.pause(origin + 5s);
    timer.pause(origin + 15s);
    require(timer.hasRun() && !timer.running() && timer.elapsed(origin + 30s) == 4s,
        "elapsed time stays fixed while paused");
    require(!timer.recordLap(origin + 30s) && timer.laps().size() == 1, "pause cannot add a lap");

    timer.start(origin + 31s);
    require(timer.recordLap(origin + 32500ms), "laps work after resuming");
    require(timer.elapsed(origin + 32500ms) == 5500ms && timer.laps().front().split == 2s,
        "paused time is excluded from the total and the lap");
    for (int i = 0; i < 7; ++i) require(timer.recordLap(origin + 33500ms + i * 1s), "record the next lap");
    require(timer.laps().size() == Stopwatch::savedLaps && timer.laps().front().number == 9 &&
        timer.laps().back().number == 5 && timer.laps().front().split == 1s,
        "history keeps only the latest laps without changing the split");

    timer.reset();
    require(!timer.hasRun() && timer.elapsed(origin + 45s) == 0s && timer.laps().empty(), "reset clears a running timer");
    timer.start(origin + 45s);
    require(timer.recordLap(origin + 46s) && timer.laps().front().number == 1 &&
        timer.laps().front().split == 1s, "the next run starts again at the first lap");
    require(timeText(1999ms) == L"00:01" && timeText(1999ms, true) == L"00:01.99",
        "display and lap precision are rounded down");
    require(timeText(59min + 59s) == L"59:59" && timeText(1h) == L"1:00:00",
        "display switches to hours at the hour boundary");
}
