#include "app/appbar_state.h"

#include <cstdio>
#include <cstdlib>

namespace {
using State = dx::AppBarState;
using Result = State::Result;

void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "app bar state: %s\n", message);
    std::exit(1);
}
bool same(const RECT& a, const RECT& b) { return EqualRect(&a, &b); }

// Windows as an app bar sees it: it may shift a request, refuse a move or accept one without effect.
struct Desktop {
    LONG shift{};
    bool refuses{}, ignores{};
    RECT window{};
    unsigned asked{}, moved{};

    Result update(State& state, const RECT& wanted) {
        return state.update(wanted, [&](RECT room) {
            ++asked;
            OffsetRect(&room, 0, shift);
            return room;
        }, [&](const RECT& room) {
            ++moved;
            if (refuses) return false;
            if (!ignores) window = room;
            return true;
        }, [&](const RECT& room) { return same(window, room); });
    }
};
constexpr RECT top{0, 0, 2560, 81};

void checkDifferentGrant() {
    State state;
    Desktop windows;
    windows.shift = 40; // Another app bar is above.
    require(windows.update(state, top) == Result::placed, "the granted room was not taken");
    require(same(*state.requested(), top) && same(state.approved(), {0, 40, 2560, 121}), "request and grant were mixed up");
    require(same(windows.window, state.approved()) && state.placed(), "the window does not stand in the grant");
    for (int i = 0; i < 5; ++i) require(windows.update(state, top) == Result::placed, "the same request failed later");
    require(windows.asked == 1 && windows.moved == 1, "an unchanged request was sent again");

    // Windows moved the window away: only the window is put back.
    windows.window = {5, 5, 10, 10};
    require(windows.update(state, top) == Result::placed && windows.asked == 1 && windows.moved == 2,
        "a displaced window was not put back alone");

    // Another monitor to the left, with another scale.
    const RECT other{-1920, 0, 0, 54};
    windows.shift = 0;
    require(windows.update(state, other) == Result::placed && windows.asked == 2 && same(state.approved(), other),
        "a new request was not sent");
}

void checkRetry() {
    State state;
    Desktop windows;
    windows.refuses = true;
    require(windows.update(state, top) == Result::retry && !state.placed(), "a refused move counted as placed");
    require(same(state.approved(), top), "the grant was lost with the move");
    // The change of the work area brings notifications at once. They must not use up the attempts.
    for (int i = 0; i < 5; ++i) require(windows.update(state, top) == Result::waiting, "a notification took the retry");
    require(windows.moved == 1 && state.failures() == 1, "an attempt was used up early");
    windows.refuses = false;
    state.retryDue();
    require(windows.update(state, top) == Result::placed && state.placed(), "the same rectangle was not tried again");
    require(windows.asked == 1 && windows.moved == 2 && !state.failures(), "the retry negotiated again");

    // Failures count in a row only.
    for (unsigned round = 0; round < State::limit * 2; ++round) {
        windows.window = {};
        windows.refuses = true;
        require(windows.update(state, top) == Result::retry, "an earlier failure was still counted");
        windows.refuses = false;
        state.retryDue();
        require(windows.update(state, top) == Result::placed, "the retry after a success failed");
    }

    // A new request does not wait for the retry of the old one.
    windows.window = {};
    windows.refuses = true;
    require(windows.update(state, top) == Result::retry, "refused before the display changed");
    windows.refuses = false;
    require(windows.update(state, {0, 0, 1920, 54}) == Result::placed, "a new request waited for an old retry");
}

void checkFallback() {
    State state;
    Desktop windows;
    windows.refuses = true;
    for (unsigned i = 1; i < State::limit; ++i) {
        require(windows.update(state, top) == Result::retry && state.failures() == i, "gave up too early");
        state.retryDue();
    }
    require(windows.update(state, top) == Result::overlay && state.overlay(), "did not give up at the limit");
    require(windows.moved == State::limit && windows.asked == 1, "wrong number of attempts");
    require(same(state.approved(), {}) && !state.placed(), "room is still reported after the fallback");
    // Nothing more is asked of Windows, not even for another rectangle, until the caller resets.
    windows.refuses = false;
    require(windows.update(state, top) == Result::overlay && windows.update(state, {0, 0, 9, 9}) == Result::overlay &&
        windows.asked == 1 && windows.moved == State::limit, "the fallback did not last");
    state.reset();
    require(windows.update(state, top) == Result::placed && windows.asked == 2, "no fresh start after the fallback");
}

void checkUnconfirmed() {
    // Accepted moves never cost the reservation, however often the window is found elsewhere.
    State state;
    Desktop windows;
    windows.ignores = true;
    for (unsigned i = 0; i < State::limit * 3; ++i)
        require(windows.update(state, top) == Result::unconfirmed && !state.placed(), "an unconfirmed place was trusted");
    require(windows.asked == 1 && !state.failures(), "an accepted move counted as a failure");
    windows.ignores = false;
    require(windows.update(state, top) == Result::placed, "the window was not moved again");
}

void checkRelease() {
    State state;
    Desktop windows;
    require(windows.update(state, top) == Result::placed, "first reservation");
    state.reset();
    require(!state.requested() && same(state.approved(), {}) && !state.placed() && !state.failures(), "a release left something");
    require(windows.update(state, top) == Result::placed && windows.asked == 2, "the same room was not requested again");

    windows.window = {};
    windows.refuses = true;
    require(windows.update(state, top) == Result::retry, "refused before the release");
    state.reset();
    windows.refuses = false;
    require(windows.update(state, top) == Result::placed, "a release left a retry waiting");
}

// The strip of the Dock at 150 %, above the visible taskbar and at the edge once the taskbar is hidden.
void checkTaskbarSwitch() {
    constexpr RECT above{0, 1410, 2560, 1528}, edge{0, 1482, 2560, 1600};
    State state;
    Desktop windows;
    unsigned asked{};
    for (int i = 0; i < 3; ++i) {
        for (const auto& strip : {above, edge}) {
            ++asked;
            require(windows.update(state, strip) == Result::placed && windows.asked == asked, "the strip did not follow the taskbar");
            require(state.approved().bottom == strip.bottom && same(windows.window, strip), "the Dock got an old edge");
            require(windows.update(state, strip) == Result::placed && windows.asked == asked, "the strip was sent twice");
        }
    }
}

// SHAppBarMessage waits for Explorer, and messages sent to our windows arrive meanwhile.
void checkNested() {
    const auto yes = [](const RECT&) { return true; };
    const auto no = [](const RECT&) { return false; };
    unsigned moved{};
    const auto move = [&](const RECT&) { ++moved; return true; };
    const RECT later{0, 0, 1920, 54};

    State state;
    auto result = state.update(top, [&](const RECT& room) {
        require(state.update(top, [](const RECT& r) { require(false, "a nested message asked again"); return r; },
            move, no) == Result::waiting, "a nested message did not leave the request alone");
        return room;
    }, move, yes);
    require(result == Result::placed && moved == 1, "the outer request was not finished");

    state.reset();
    moved = 0;
    result = state.update(top, [&](const RECT& room) {
        require(state.update(later, [](const RECT& r) { return r; }, move, yes) == Result::placed, "a nested display change");
        return room;
    }, move, yes);
    require(result == Result::superseded && moved == 1 && same(state.approved(), later), "an old answer replaced the new one");

    state.reset();
    moved = 0;
    result = state.update(top, [&](const RECT& room) { state.reset(); return room; }, move, yes);
    require(result == Result::superseded && !moved && !state.requested() && same(state.approved(), {}),
        "an answer after the release was used");
}
}

int main() {
    checkDifferentGrant();
    checkRetry();
    checkFallback();
    checkUnconfirmed();
    checkRelease();
    checkTaskbarSwitch();
    checkNested();
    std::puts("app bar state: ok");
}
