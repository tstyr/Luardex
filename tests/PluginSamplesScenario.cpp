// The parts of the official sample plugins that can be checked without a desktop, and the SDK's Refresher.
#include "../samples/plugins/gpu-monitor/engines.h"
#include "../samples/plugins/media-control/text.h"
#include "../samples/plugins/media-control/wait.h"
#include "../samples/plugins/pomodoro/pomodoro.h"
#include "../samples/plugins/system-monitor/usage.h"
#include "../sdk/cpp/luardex_refresher.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace {
using namespace std::chrono_literals;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "failed: %s\n", what);
    std::exit(1);
}

void checkCpu() {
    require(cpuUsage({100, 300, 100}, {150, 400, 200}) == 0.75, "busy is what was not idle");
    require(cpuUsage({0, 0, 0}, {100, 100, 0}) == 0.0, "an idle machine reads as zero");
    require(!cpuUsage({5, 5, 5}, {5, 5, 5}), "no time gives no figure");
    require(!cpuUsage({10, 10, 10}, {9, 20, 20}), "a counter that went backwards gives no figure");
    require(!cpuUsage({0, 0, 0}, {50, 10, 10}), "more idle than total gives no figure");
}

void checkGpu() {
    const auto load = gpuLoad({
        {L"pid_1_luid_0x0_0xA_phys_0_eng_0_engtype_3D", 30},
        {L"pid_2_luid_0x0_0xA_phys_0_eng_0_engtype_3D", 25},
        {L"pid_1_luid_0x0_0xA_phys_0_eng_1_engtype_3D", 40},
        {L"pid_1_luid_0x0_0xA_phys_0_eng_2_engtype_VideoDecode", 80},
        {L"pid_1_luid_0x0_0xB_phys_0_eng_2_engtype_VideoDecode", 90},
        {L"pid_2_luid_0x0_0xB_phys_0_eng_2_engtype_VideoDecode", 30},
        {L"unrelated", 70},
        {L"pid_1_luid_0x0_0xA_phys_0_eng_3_engtype_Copy", -1},
    });
    require(load.busiest == 100, "the busiest engine, capped at 100");
    require(load.types.size() == 2 && load.types[0].first == L"VideoDecode" && load.types[0].second == 100 &&
        load.types[1].first == L"3D" && load.types[1].second == 55, "processes add up per engine, not across engines");
    const auto none = gpuLoad({});
    require(none.busiest == 0 && none.types.empty(), "no instances");
}

void checkText() {
    require(shown(L"a\nb\tc\x7F" L"d") == L"a b c d", "control characters become spaces");
    require(shown(std::wstring(200, L'x')) == std::wstring(39, L'x') + L"\u2026", "long text is cut and marked");
    require(shown(std::wstring(40, L'x')) == std::wstring(40, L'x'), "text that fits is left alone");
    require(shown(std::wstring(30, L'\u3042')) == std::wstring(19, L'\u3042') + L"\u2026", "wide characters count twice");
    require(shown(L"ab\xD83D\xDE00z", 4) == L"ab\u2026", "a surrogate pair is not split");
    require(shown(L"ab\xD83D\xDE00", 4) == L"ab\xD83D\xDE00", "a pair that fits is kept");
}

void checkPomodoro() {
    Pomodoro timer;
    const Pomodoro::Time start{};
    require(!timer.running() && !timer.resting() && timer.left(start) == 25min, "starts stopped at 25 minutes");
    timer.lengths(10min, 2min);
    require(timer.left(start) == 10min, "a new length applies to a phase not yet started");
    timer.start(start);
    require(timer.running() && timer.left(start + 4min) == 6min, "time runs down");
    timer.pause(start + 4min);
    require(!timer.running() && timer.left(start + 100min) == 6min, "a paused timer keeps its time");
    timer.lengths(20min, 2min);
    require(timer.left(start) == 6min, "a new length does not change a phase under way");
    timer.start(start + 100min);
    require(!timer.advance(start + 105min), "not over yet");
    require(timer.advance(start + 106min), "over");
    require(!timer.running() && timer.resting() && timer.finished() == 1 && timer.left(start) == 2min,
        "the break is offered and does not start itself");
    require(!timer.advance(start + 200min), "a stopped timer does not move on");
    timer.start(start);
    require(timer.advance(start + 2min) && !timer.resting() && timer.finished() == 1, "a break is not counted");
    timer.skip();
    require(timer.resting() && timer.finished() == 1, "skipping does not count");
    timer.reset();
    require(!timer.running() && timer.left(start) == 2min, "reset");
}

void checkRefresher() {
    std::atomic<int> ticks = 0;
    luardex::Refresher refresher;
    require(!refresher.running(), "idle until started");
    const auto until = [&](int count) {
        for (int step = 0; step < 500 && ticks < count; ++step) Sleep(10);
        return ticks >= count;
    };
    std::atomic<int> ended = 0;
    const auto ends = [&](int count) {
        for (int step = 0; step < 500 && ended < count; ++step) Sleep(10);
        return ended >= count;
    };
    refresher.every(1h, [&] { ++ticks; }, true, [&] { ++ended; });
    require(refresher.running() && until(1), "ticks at once when asked to");
    refresher.stop();
    require(!refresher.running() && ends(1) && ticks == 1, "stopping ends the schedule without a tick");
    refresher.stop();
    Sleep(150);
    require(ended == 1, "a schedule ends once");
    ticks = 0;
    refresher.every(1ms, [&] { ++ticks; }, false, [&] { ++ended; });
    require(until(3), "keeps ticking");
    // Another start ends the schedule before it and takes its place.
    std::atomic<int> others = 0;
    refresher.every(1ms, [&] { ++others; });
    require(ends(2), "replaced");
    const int left = ticks;
    Sleep(350);
    require(ticks == left && others >= 2, "only the new schedule runs");
    refresher.stop();
    Sleep(200);
    const int stopped = others;
    Sleep(300);
    require(others == stopped, "nothing runs after stop");
    // A wait shorter than the floor is raised to it.
    ticks = 0;
    const auto from = GetTickCount64();
    refresher.every(0ms, [&] { ++ticks; });
    require(until(3) && GetTickCount64() - from >= 250, "does not spin");
    refresher.stop();
    // Neither stop() nor start() waits for a tick that is under way.
    ticks = 0;
    ended = 0;
    refresher.every(1h, [&] { ++ticks; Sleep(1500); }, true, [&] { ++ended; });
    require(until(1), "the slow tick began");
    const auto before = GetTickCount64();
    refresher.stop();
    refresher.every(1h, [&] { ++ticks; }, true);
    require(GetTickCount64() - before < 1000 && ended == 0, "returns at once");
    require(until(2) && ended == 1, "the slow schedule ended before the next one ticked");
    refresher.stop();
    // Destroying it waits and ends the schedule.
    ended = 0;
    {
        luardex::Refresher scoped;
        ticks = 0;
        scoped.every(1h, [&] { ++ticks; }, true, [&] { ++ended; });
        require(until(1), "the scoped one ticked");
    }
    require(ended == 1, "destroying ends the schedule");
}

winrt::Windows::Foundation::IAsyncAction after(std::chrono::milliseconds delay, bool fail) {
    co_await winrt::resume_after(delay);
    if (fail) winrt::throw_hresult(E_FAIL);
}

// The media sample's wait. A call slower than any step of a polling wait must still succeed.
void checkWait() {
    winrt::init_apartment();
    const std::stop_token none;
    require(finished(after(200ms, false), none), "a slow call succeeds");
    require(!finished(after(10ms, true), none), "a failed call is not a success");
    auto before = GetTickCount64();
    require(!finished(after(10s, false), none, 50ms) && GetTickCount64() - before < 2000, "gives up at the limit");
    std::stop_source source;
    source.request_stop();
    before = GetTickCount64();
    require(!finished(after(10s, false), source.get_token()) && GetTickCount64() - before < 1000,
        "stopping does not wait");
    winrt::uninit_apartment();
}
}

int main() {
    checkCpu();
    checkGpu();
    checkText();
    checkPomodoro();
    checkRefresher();
    checkWait();
    return 0;
}
