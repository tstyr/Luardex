#pragma once
#include "app/app_ids.h"
#include "core/storage.h"
#include "services/config.h"

namespace dx {
// Owned by the UI thread. Only automatic saves go through here: importing or resetting
// settings is an explicit write, including in safe mode.
class SettingsSave {
public:
    Config::Unread unread; // Kept from load until Config::save has secured both files.

    void changed(HWND bar) {
        dirty_ = true;
        failures_ = 0;
        schedule(bar, 350);
    }

    void timer(HWND bar, const Config& config) {
        // KillTimer cannot retract a WM_TIMER already in the queue. An old message
        // must not write a newer edit early, or rotate its backup a second time.
        if (!due_) return;
        const auto now = ticks();
        if (now < due_) {
            if (armed_) arm(bar, static_cast<UINT>(due_ - now));
            return;
        }
        flush(bar, config);
        if (!dirty_) return;
        // Another program may be holding the file. After three retries keep the
        // unsaved edit for the next change, sign-out or shutdown.
        if (++failures_ <= 3) schedule(bar, 2000u * failures_);
    }

    void tick(HWND bar, const Config& config) {
        if (due_ && !armed_) timer(bar, config);
    }

    void flush(HWND bar, const Config& config) {
        if (armed_) KillTimer(bar, saveTimer);
        armed_ = false;
        due_ = 0;
        if (!dirty_) return;
        if (config.save(unread)) dirty_ = false;
        else log(L"Settings save failed");
    }

private:
    void schedule(HWND bar, UINT delay) {
        const auto previous = due_;
        due_ = ticks() + delay;
        // During a drag, move just the deadline. Re-arm when the current timer fires.
        if (!armed_ || due_ < previous) arm(bar, delay);
    }

    void arm(HWND bar, UINT delay) {
        if (SetTimer(bar, saveTimer, delay, nullptr)) {
            armed_ = true;
            return;
        }
        if (armed_) KillTimer(bar, saveTimer);
        armed_ = false;
        log(L"Settings timer unavailable; retrying on the regular tick");
    }

    ULONGLONG due_{};
    unsigned failures_{};
    bool dirty_{}, armed_{};
};
}
