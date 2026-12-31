#pragma once
// Periodic work for a plugin. Start it when something of the plugin comes on screen and stop it when that
// leaves, so that nothing runs while nothing is shown.
//
// start() and stop() return at once. They are called from callbacks, and the host's next request waits behind
// a callback, so neither waits for a tick that is under way. What tick touches is therefore best left to the
// timer's thread alone: clean it up in stopped, which runs there after the last tick.
#include "luardex_plugin.h"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace luardex {
// Call start(), every() and stop() from the thread that run() calls the callbacks on. Declare a Refresher
// after whatever its functions use: destroying it waits for them to finish.
class Refresher {
public:
    using Delay = std::chrono::milliseconds;
    static constexpr Delay shortest{100}; // A shorter wait from next() is raised to this.
    static constexpr Delay afterError{1000}; // The wait when next() throws.

    Refresher() = default;
    Refresher(const Refresher&) = delete;
    Refresher& operator=(const Refresher&) = delete;

    // next: how long to wait before the following tick. tick: what to do then; without one the host is asked
    // to draw again. immediately: tick once before the first wait. stopped: called when this schedule ends,
    // by stop(), by another start() or by the destructor. All run on the timer's own thread. An exception from one
    // of them is logged and costs that call alone.
    void start(std::function<Delay()> next, std::function<void()> tick = {}, bool immediately = false,
        std::function<void()> stopped = {}) {
        replace(Schedule{std::move(next), std::move(tick), std::move(stopped), immediately});
        active_ = true;
        if (!thread_.joinable()) thread_ = std::jthread([this](std::stop_token stop) { run(stop); });
    }
    void every(Delay period, std::function<void()> tick = {}, bool immediately = false,
        std::function<void()> stopped = {}) {
        start([period] { return period; }, std::move(tick), immediately, std::move(stopped));
    }
    // No tick begins after this; one that is already running finishes on its own.
    void stop() {
        if (!active_) return;
        active_ = false;
        replace(std::nullopt);
    }
    bool running() const { return active_; }

private:
    struct Schedule {
        std::function<Delay()> next;
        std::function<void()> tick, stopped;
        bool immediately{};
    };
    void replace(std::optional<Schedule> schedule) {
        {
            const std::lock_guard lock(mutex_);
            waiting_ = std::move(schedule);
            ++generation_;
        }
        wake_.notify_all();
    }
    void run(std::stop_token stop) {
        winrt::init_apartment();
        {
            std::unique_lock lock(mutex_);
            bool host = true;
            while (host && wake_.wait(lock, stop, [this] { return waiting_.has_value(); })) {
                Schedule schedule = std::move(*waiting_);
                waiting_.reset();
                const auto generation = generation_;
                const auto replaced = [this, generation] { return generation_ != generation; };
                bool due = schedule.immediately;
                while (!stop.stop_requested() && !replaced()) {
                    lock.unlock();
                    if (due) host = once(schedule.tick);
                    Delay wait = afterError;
                    if (host) host = once([&] { wait = schedule.next(); });
                    lock.lock();
                    if (!host) break;
                    wake_.wait_for(lock, stop, wait < shortest ? shortest : wait, replaced);
                    due = true;
                }
                lock.unlock();
                if (schedule.stopped) once(schedule.stopped);
                lock.lock();
            }
        }
        winrt::uninit_apartment();
    }
    // False once the host has gone and there is nothing left to tell.
    static bool once(const std::function<void()>& work) {
        try {
            try {
                if (work) work();
                else invalidate();
            } catch (const OutputClosed&) {
                return false;
            } catch (...) {
                log(L"A periodic update failed");
            }
        } catch (...) {
            return false;
        }
        return true;
    }
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<Schedule> waiting_; // To be taken up by the thread.
    unsigned long long generation_{};
    bool active_{};        // Used by the caller's thread only.
    std::jthread thread_;  // Last, so that it ends before the rest goes.
};
}
