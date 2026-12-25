#pragma once
// Wakes once at a moment of the clock. A span that is waited for stands still while the PC sleeps, so a timer of
// the thread pool is set to a date instead: that counts the sleep and fires as soon as the PC has woken. No thread
// and no window of its own.
#include "luardex_plugin.h"
#include <windows.h>
#include <functional>
#include <utility>

namespace weatherview {
class Wake {
public:
    // wake: what to do then. It runs on a thread of the pool.
    explicit Wake(std::function<void()> wake)
        : wake_(std::move(wake)), timer_(CreateThreadpoolTimer(fired, this, nullptr)) {}
    ~Wake() {
        if (!timer_) return;
        off();
        WaitForThreadpoolTimerCallbacks(timer_, TRUE);
        CloseThreadpoolTimer(timer_);
    }
    Wake(const Wake&) = delete;
    Wake& operator=(const Wake&) = delete;

    // seconds: since 1970 (UTC). Replaces the moment that was set before.
    void at(long long seconds) {
        if (!timer_) {
            luardex::log(L"The weather cannot wake by itself");
            return;
        }
        // Half a second past it, so that the clock read then has reached it.
        const auto ticks = static_cast<unsigned long long>(seconds + 11644473600LL) * 10000000ull + 5000000ull;
        FILETIME due{static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
        SetThreadpoolTimer(timer_, &due, 0, 0);
    }
    void off() {
        if (timer_) SetThreadpoolTimer(timer_, nullptr, 0, 0);
    }

private:
    static void CALLBACK fired(PTP_CALLBACK_INSTANCE, void* self, PTP_TIMER) {
        try {
            static_cast<Wake*>(self)->wake_();
        } catch (...) {
            // The host is gone, and there is nothing left to tell.
        }
    }
    std::function<void()> wake_;
    PTP_TIMER timer_;
};
}
