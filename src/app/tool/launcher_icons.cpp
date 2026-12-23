#include "app/tool/launcher_icons.h"
#include <objbase.h>
#include <deque>
#include <mutex>
#include <thread>

namespace dx::launcher {
struct SharpIcons::State {
    struct Wanted {
        std::wstring target;
        int side{};
    };
    std::mutex mutex;
    std::deque<Wanted> waiting;
    std::vector<Icon> done;
    HWND owner{};
    UINT message{};
    unsigned generation{}; // Raised by cancel(): what a thread loaded for an earlier one is dropped.
    bool running{}, posted{};
};

SharpIcons::SharpIcons() : state_(std::make_shared<State>()) {}
SharpIcons::~SharpIcons() { cancel(); }

void SharpIcons::attach(HWND owner, UINT message) {
    std::lock_guard lock(state_->mutex);
    state_->owner = owner;
    state_->message = message;
}

bool SharpIcons::ask(const std::wstring& target, int side) {
    if (target.empty() || side <= 0) return false;
    {
        std::lock_guard lock(state_->mutex);
        // The tile that was drawn last is the one on screen now.
        state_->waiting.push_front({target, std::min(side, 256)});
        if (state_->running) return true;
        state_->running = true;
    }
    try {
        // The thread keeps the state alive, not this object: a slow answer of the shell may come after the
        // launcher, or the app, has gone.
        std::thread([state = state_] {
            // The shell gives its icons only to a thread that has joined COM.
            const bool apartment = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
            {
                DockImages images;
                for (;;) {
                    State::Wanted wanted;
                    unsigned generation{};
                    {
                        std::lock_guard lock(state->mutex);
                        if (state->waiting.empty() || !apartment) {
                            state->waiting.clear();
                            state->running = false;
                            break;
                        }
                        wanted = std::move(state->waiting.front());
                        state->waiting.pop_front();
                        generation = state->generation;
                    }
                    Icon icon{wanted.target, wanted.side, {}};
                    try {
                        icon.image = images.load(wanted.target, wanted.side);
                    } catch (...) {
                        // Answered without a picture: the tile keeps the smaller icon that it shows already.
                    }
                    std::lock_guard lock(state->mutex);
                    if (generation != state->generation) continue;
                    state->done.push_back(std::move(icon));
                    if (!state->posted && state->owner) state->posted = PostMessageW(state->owner, state->message, 0, 0) != FALSE;
                }
            }
            if (apartment) CoUninitialize();
        }).detach();
    } catch (...) {
        std::lock_guard lock(state_->mutex);
        state_->waiting.clear();
        state_->running = false;
        return false;
    }
    return true;
}

std::vector<SharpIcons::Icon> SharpIcons::take() {
    std::lock_guard lock(state_->mutex);
    state_->posted = false;
    return std::exchange(state_->done, {});
}

void SharpIcons::cancel() {
    std::lock_guard lock(state_->mutex);
    ++state_->generation;
    state_->waiting.clear();
    state_->done.clear();
    state_->posted = false;
}
}
