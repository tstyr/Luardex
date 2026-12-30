#include "recovery/taskbar_transaction.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "taskbar transaction: %s\n", message);
    std::exit(1);
}
struct Tray { unsigned window, pid, created; };
struct Desktop {
    std::vector<Tray> targets{{10, 4, 80}, {20, 4, 80}, {30, 4, 80}};
    std::string journal;
    unsigned created{80}, attempts{};
    bool writable{true}, guard{true}, restart{}, loseGuard{}, refused{};

    bool run() {
        return dx::journalAndHide(targets, [&](const std::string& bytes) {
            if (!writable) return false;
            journal = bytes;
            if (restart) ++created; // Same HWND and PID, new Explorer.
            return true;
        }, [&](Tray t) { return t.created == created; }, [&] { return guard; }, [&](Tray) {
            ++attempts;
            if (loseGuard) guard = false;
            return !refused;
        });
    }
};
}

// An explicit restore, and then an Explorer that comes back with the old auto-hide state.
void checkRestoredSpace() {
    using Space = dx::RestoredSpace;
    using Check = Space::Check;
    unsigned calls{}, asked{};
    bool available{true};
    const auto recheck = [&](unsigned previous) { ++calls; asked = previous; return available; };

    Space space;
    space.explorerRestarted(100);
    require(space.check(100, recheck) == Check::idle && !calls, "nothing was restored");
    space.remember(2, 1000);
    require(space.check(1500, recheck) == Check::idle && !calls, "Explorer still runs");

    // Another restore holds the journal once.
    space.explorerRestarted(2000);
    available = false;
    require(space.check(2000, recheck) == Check::waiting && calls == 1, "the journal is held");
    available = true;
    require(space.check(3000, recheck) == Check::settled && calls == 2 && asked == 2, "asked again with the same value");
    require(space.check(4000, recheck) == Check::idle && calls == 2, "settled once");
    // Replaced again before it saved the state.
    space.explorerRestarted(5000);
    require(space.check(5000, recheck) == Check::settled && calls == 3, "a second new Explorer");

    // The last moment counts, for the restart as for the attempts after it.
    Space edge;
    edge.remember(0, 1000);
    edge.explorerRestarted(1000 + Space::patience);
    available = false;
    const auto last = 1000 + 2 * Space::patience;
    require(edge.check(last, recheck) == Check::waiting, "the last attempt");
    require(edge.check(last + 1, recheck) == Check::expired, "attempts end");
    edge.explorerRestarted(last + 2);
    require(edge.check(last + 2, recheck) == Check::idle, "expired values are gone");
    Space late;
    late.remember(0, 1000);
    late.explorerRestarted(1001 + Space::patience);
    available = true;
    require(late.check(1001 + Space::patience, recheck) == Check::idle, "a late restart");

    // Hiding the taskbar again writes a record of its own.
    Space hidden;
    hidden.remember(0, 1000);
    hidden.explorerRestarted(2000);
    hidden.forget();
    require(hidden.check(2000, recheck) == Check::idle, "a new hide");
    // So does another explicit restore, which begins anew.
    hidden.remember(0, 1000);
    hidden.explorerRestarted(2000);
    hidden.remember(2, 3000);
    require(hidden.check(3000, recheck) == Check::idle, "a newer restore");
}

int main() {
    checkRestoredSpace();
    Desktop normal;
    require(normal.run() && normal.attempts == 3 &&
        normal.journal == "DesktopExtension taskbar 1\n10 4 80\n20 4 80\n30 4 80\n", "journal format or monitors");
    Desktop invalid;
    invalid.targets.back().created = 0;
    require(!invalid.run() && invalid.journal.empty() && !invalid.attempts, "incomplete identity");
    Desktop failed;
    failed.writable = false;
    require(!failed.run() && !failed.attempts, "failed flush");
    Desktop replaced;
    replaced.restart = true;
    require(!replaced.run() && !replaced.attempts && replaced.journal == normal.journal, "stale window");
    Desktop stopped;
    stopped.loseGuard = true;
    require(!stopped.run() && stopped.attempts == 1 && stopped.journal == normal.journal, "guard exited");
    Desktop refused;
    refused.refused = true;
    require(!refused.run() && refused.attempts == 1 && refused.journal == normal.journal, "hide failed");

    require(dx::parseBarState("DesktopExtension taskbar-space 1\r\n2\r\n") == 2, "CRLF record");
    require(dx::parseBarState("DesktopExtension taskbar-space 1\n0\n") == 0, "LF record");
    for (auto tail : {"", "0", "0\r", "0\nextra", "1\n", "3\n", "4\n", "02\n"})
        require(!dx::parseBarState(std::string(dx::barStateHeader) + "\n" + tail), "damaged record");
}
