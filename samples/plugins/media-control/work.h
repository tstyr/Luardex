#pragma once
// What there is to do for the thread that listens, and how it sleeps until then.
#include "timing.h"
#include <condition_variable>
#include <mutex>
#include <optional>
#include <stop_token>

struct Signal {
    std::mutex mutex;
    std::condition_variable_any wake;
    unsigned work = 0;
    // Wakes only for what was not raised already: a player may report many times before it is read.
    void raise(unsigned what) {
        bool news;
        {
            const std::lock_guard lock(mutex);
            news = (work & what) != what;
            work |= what;
        }
        if (news) wake.notify_all();
    }
    // Under the lock: sleeps until there is work, until `until` or until ended(), and takes the work. What is in
    // `slow` is taken no sooner than `slowFrom`, so that reports which follow each other closely are read together.
    template <typename Ended>
    unsigned take(std::unique_lock<std::mutex>& lock, const std::stop_token& stop,
        std::optional<SteadyClock::time_point> until, unsigned slow, SteadyClock::time_point slowFrom, Ended ended) {
        const bool held = (work & slow) != 0;
        if (held && (!until || slowFrom < *until)) until = slowFrom;
        const auto something = [&] {
            // One that is raised during the sleep ends it, so that the sleep is set anew for it.
            return ended() || (work & ~slow) != 0 || ((work & slow) != 0 && (!held || SteadyClock::now() >= slowFrom));
        };
        if (until) wake.wait_until(lock, stop, *until, something);
        else wake.wait(lock, stop, something);
        const unsigned taken = SteadyClock::now() >= slowFrom ? work : work & ~slow;
        work &= ~taken;
        return taken;
    }
};
