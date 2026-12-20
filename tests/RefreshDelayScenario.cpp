#include "app/refresh_delay.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

using dx::RefreshDelay;

namespace {
void require(bool value, const char* message) {
    if (value) return;
    std::fprintf(stderr, "refresh delay: %s\n", message);
    std::exit(1);
}
// Plays one event every `gap` ms through a single timer and returns the longest time an event waited.
ULONGLONG longestWait(ULONGLONG gap, int& refreshes) {
    RefreshDelay delay;
    ULONGLONG due = 0, waiting = 0, longest = 0;
    refreshes = 0;
    for (ULONGLONG now = 1000; now < 6000; ++now) {
        if ((now - 1000) % gap == 0) {
            if (!delay.pending) waiting = now;
            if (delay.event(now)) due = now + RefreshDelay::quietMs;
        }
        if (due && now >= due) {
            due = 0;
            delay.done();
            ++refreshes;
            if (now - waiting > longest) longest = now - waiting;
        }
    }
    return longest;
}
}

int main() {
    int refreshes = 0;
    require(longestWait(1000, refreshes) == RefreshDelay::quietMs && refreshes == 5, "a single event waits quietMs");
    for (const ULONGLONG gap : {1, 16, 50, 99}) {
        const auto wait = longestWait(gap, refreshes);
        require(wait <= RefreshDelay::longestMs, "a steady stream is refreshed within longestMs");
        require(refreshes >= 8 && refreshes <= 13, "a steady stream is still gathered");
    }
    RefreshDelay delay;
    require(delay.event(0) && delay.event(400) && !delay.event(401), "restarts stop near the limit");
    delay.done();
    require(delay.event(402), "a new burst starts again");
    return 0;
}
