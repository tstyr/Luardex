#include "app/bar/taskbar_peek.h"

#include <cstdio>
#include <cstdlib>

using dx::TaskbarPeek;

namespace {
void require(bool value, const char* message) {
    if (value) return;
    std::fprintf(stderr, "taskbar peek: %s\n", message);
    std::exit(1);
}

constexpr ULONGLONG unused = TaskbarPeek::unusedMs, left = TaskbarPeek::leftMs;

void checkIdle() {
    TaskbarPeek peek;
    require(!peek.active() && !peek.update(false, 1000000), "nothing was shown, so nothing is hidden");
    peek.start(1000);
    require(peek.active() && !peek.update(false, 1000 + unused - 1), "too early for an unused show");
    require(peek.update(false, 1000 + unused), "an unused show ends");
    require(!peek.active() && !peek.update(false, 1000 + unused * 2), "it ends only once");
}

void checkUsed() {
    TaskbarPeek peek;
    peek.start(0);
    require(!peek.update(true, unused * 5), "never hidden while in use");
    require(!peek.update(true, unused * 9), "however long the use lasts");
    require(!peek.update(false, unused * 9 + left - 1), "too early after leaving");
    require(!peek.update(true, unused * 9 + left), "coming back keeps it");
    require(peek.update(false, unused * 9 + left * 2), "gone after the user left");
}

void checkCancelAndRestart() {
    TaskbarPeek peek;
    peek.start(0);
    peek.cancel();
    require(!peek.active() && !peek.update(false, unused * 2), "a cancelled show is left as it is");
    peek.start(0);
    require(!peek.update(true, 10), "in use");
    peek.start(20); // Asked for again.
    require(!peek.update(false, 20 + left), "a new request waits for the user again");
    require(peek.update(false, 20 + unused), "and then ends");
}
}

int main() {
    checkIdle();
    checkUsed();
    checkCancelAndRestart();
    return 0;
}
