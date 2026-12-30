#include "update/settle.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
using dx::update::Recovery;
using dx::update::UpdaterWait;

void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "update settle: %s\n", message);
    std::exit(1);
}
// A start beside an unfinished update. Time passes only in the waits.
struct Start {
    unsigned long long time{1000};
    int unfinished{1};               // Looks at the record until it is finished; -1 is never.
    std::vector<UpdaterWait> waits;  // What each wait for an updater finds, then none.
    std::vector<Recovery> recoveries;
    unsigned long long waitTakes{}, recoveryTakes{};
    std::string calls;
    unsigned long long given{};      // The time the last recovery was allowed.

    bool run() {
        return dx::update::settleUpdate(90000ull, [&] {
            if (unfinished > 0) return unfinished-- > 0;
            return unfinished < 0;
        }, [&](unsigned long long most) {
            calls += 'w';
            const auto result = waits.empty() ? UpdaterWait::none : waits.front();
            if (!waits.empty()) waits.erase(waits.begin());
            time += result == UpdaterWait::timeout ? most : result == UpdaterWait::ended ? waitTakes : 0;
            return result;
        }, [&](unsigned long long most) {
            calls += 'r';
            given = most;
            const auto result = recoveries.empty() ? Recovery::ended : recoveries.front();
            if (!recoveries.empty()) recoveries.erase(recoveries.begin());
            time += result == Recovery::running ? most : recoveryTakes;
            return result;
        }, [&] { return time; }, [&](unsigned pause) { time += pause; });
    }
};
}

int main() {
    Start settled;
    settled.unfinished = 0;
    require(settled.run() && settled.calls.empty(), "nothing to wait for");

    Start cut;
    require(cut.run() && cut.calls == "wr" && cut.given == 90000, "a cut-off update is recovered");

    Start missing;
    missing.unfinished = -1;
    missing.recoveries = {Recovery::missing};
    require(missing.run() && missing.calls == "wr", "without an updater the start goes on");

    // The updater at work finishes the update itself.
    Start working;
    working.waits = {UpdaterWait::ended};
    working.waitTakes = 20000;
    require(working.run() && working.calls == "w", "a finished updater leaves nothing to recover");

    // It ended without finishing: what is left of the time goes to the recovery.
    Start left;
    left.unfinished = 2;
    left.waits = {UpdaterWait::ended};
    left.waitTakes = 20000;
    require(left.run() && left.calls == "wwr" && left.given == 69900, "the limit is shared");

    // Two starts at once: the other one's recovery has the mutex.
    Start second;
    second.unfinished = 2;
    second.recoveries = {Recovery::busy};
    second.waits = {UpdaterWait::none, UpdaterWait::ended};
    require(second.run() && second.calls == "wrw", "the other recovery is waited for");

    // The recovery does not come back. The start gives up in time and starts no second one.
    Start stuck;
    stuck.unfinished = -1;
    stuck.recoveries = {Recovery::running};
    require(!stuck.run() && stuck.calls == "wr" && stuck.time == 91000, "a stuck recovery held up the start");

    Start slow;
    slow.unfinished = -1;
    slow.waits = {UpdaterWait::timeout};
    require(!slow.run() && slow.calls == "w" && slow.time == 91000, "an updater still at work");

    // Always busy: the attempts end with the limit too.
    Start busy;
    busy.unfinished = -1;
    busy.recoveries.assign(1000, Recovery::busy);
    require(!busy.run() && busy.time >= 91000 && busy.time < 91500, "attempts without an end");
}
