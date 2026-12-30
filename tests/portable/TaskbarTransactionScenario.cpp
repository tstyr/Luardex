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

int main() {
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
