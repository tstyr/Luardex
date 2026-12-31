#pragma once
#include "core/common.h"
#include <optional>

namespace dx {
// The room that one of our app bars holds in the work area. ABM_SETPOS always reports success and may answer with
// another rectangle, and moving the window is a separate call that can fail. So what was asked for, what Windows
// granted and whether the window stands there are kept apart. Nothing here calls Windows.
class AppBarState {
public:
    static constexpr unsigned limit = 3; // Moves refused in a row before the room is given up.
    static constexpr UINT retryMs = 250;
    enum class Result {
        placed,      // The window stands in the granted room.
        unconfirmed, // The move was accepted, but the window stands elsewhere. The next event moves it again.
        retry,       // The move was refused: call retryDue() and update() again in retryMs.
        waiting,     // That retry is still to come.
        overlay,     // Refused too often: remove the app bar and draw over the windows until reset().
        superseded   // Windows sent a newer request or a release while it answered this one.
    };

    // `negotiate(wanted)` returns the granted rectangle, `move(granted)` whether Windows accepted the move and
    // `stands(granted)` whether the window is there. An unchanged request is not negotiated again, even if the
    // grant differs from it: that would change the work area, whose notification leads back here.
    Result update(const RECT& wanted, auto&& negotiate, auto&& move, auto&& stands) {
        if (overlay_) return Result::overlay;
        const bool fresh = !requested_ || !EqualRect(&*requested_, &wanted);
        if (fresh) {
            // Before asking: the answer can bring a notification that ends up here while we still wait for it.
            requested_ = wanted;
            const auto turn = ++turn_;
            negotiating_ = true;
            placed_ = waiting_ = false;
            failures_ = 0;
            const RECT granted = negotiate(wanted);
            if (turn != turn_) return Result::superseded;
            negotiating_ = false;
            approved_ = granted;
        } else if (negotiating_ || waiting_) return Result::waiting;
        if (!fresh && stands(approved_)) {
            placed_ = true;
            failures_ = 0;
            return Result::placed;
        }
        placed_ = false;
        if (move(approved_)) {
            failures_ = 0;
            placed_ = stands(approved_);
            return placed_ ? Result::placed : Result::unconfirmed;
        }
        if (++failures_ < limit) {
            waiting_ = true;
            return Result::retry;
        }
        overlay_ = true;
        approved_ = {};
        return Result::overlay;
    }
    void retryDue() { waiting_ = false; }
    // The app bar was removed, or may be tried afresh.
    void reset() {
        requested_.reset();
        approved_ = {};
        failures_ = 0;
        placed_ = waiting_ = overlay_ = negotiating_ = false;
        ++turn_; // An answer still under way belongs to the past.
    }

    const std::optional<RECT>& requested() const { return requested_; }
    const RECT& approved() const { return approved_; } // Empty while there is none.
    bool placed() const { return placed_; }
    bool overlay() const { return overlay_; }
    unsigned failures() const { return failures_; }

private:
    std::optional<RECT> requested_;
    RECT approved_{};
    unsigned failures_{}, turn_{};
    bool placed_{}, waiting_{}, overlay_{}, negotiating_{};
};
}
