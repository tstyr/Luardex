#pragma once

// How a start waits for an update that is switching versions, and has a cut-off one undone. Apart from the
// processes and the mutex it waits for, so that the order and the limit can be tested without them.
namespace dx::update {
enum class UpdaterWait { none, ended, timeout };
// busy: another updater got there first. running: it did not end in the time it was given, and goes on.
enum class Recovery { missing, ended, busy, running };

// unfinished() asks the record. wait(most) waits for an updater at work, recover(most) starts one for the recovery
// and waits for it, both for so many milliseconds. False when the limit is over with an updater still at work:
// starting a version then could undo its health check. The recovery itself is not repeated.
template<class Time, class Unfinished, class Wait, class Recover, class Now, class Pause>
bool settleUpdate(Time limit, Unfinished unfinished, Wait wait, Recover recover, Now now, Pause pause) {
    const Time deadline = now() + limit;
    const auto left = [&]() -> Time {
        const Time time = now();
        return time < deadline ? deadline - time : 0;
    };
    for (;;) {
        if (!unfinished()) return true;
        auto most = left();
        if (!most) return false;
        const auto waited = wait(most);
        if (waited == UpdaterWait::timeout) return false;
        if (waited == UpdaterWait::ended) {
            pause(100); // Others may still hold the mutex open for a moment.
            continue;
        }
        most = left();
        if (!most) return false;
        switch (recover(most)) {
        case Recovery::missing:
        case Recovery::ended: return true; // It had its turn; the caller looks at what it left.
        case Recovery::running: return false;
        case Recovery::busy: break;
        }
        pause(200);
    }
}
}
