#pragma once
// Shows or opens one item on a thread of its own: the shell may take long, on a drive of the network above all,
// and the plugin has to go on reading what the host sends. What does it is handed in.
#include <objbase.h>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

class Opener {
public:
    // False when it could not be done. It runs with COM initialized on that thread. Neither function may use what
    // belongs to the owner of the Opener: the thread is not waited for and may outlive it.
    using Act = std::function<bool(bool open, const std::wstring& path)>;
    // Makes the thread that does it; it throws when there is none to be had.
    using Start = std::function<std::thread(std::function<void()>)>;

    // changed is called on that thread when there is something else to say.
    Opener(Act act, std::function<void()> changed,
        Start start = [](std::function<void()> body) { return std::thread(std::move(body)); })
        : state_(std::make_shared<State>(std::move(act), std::move(changed))), start_(std::move(start)) {}

    // open: run it as a double click does, and otherwise show it in its folder. One at a time: false, and nothing
    // is done, while the one before has not returned. False as well, and notice() says why, without a thread.
    bool start(bool open, std::wstring path) {
        State& state = *state_;
        {
            const std::lock_guard lock(state.mutex);
            state.failure.clear();
            state.refused = state.busy;
            if (state.busy) return false;
            state.busy = true;
        }
        try {
            start_([shared = state_, open, path = std::move(path)] { run(shared, open, path); }).detach();
        } catch (...) { // Left busy, every later press would be told to wait for this one.
            const std::lock_guard lock(state.mutex);
            state.busy = false;
            state.failure = L"操作を始められませんでした。もう一度押すと、試し直します";
            return false;
        }
        return true;
    }
    // What to tell the user about the last press. Empty when there is nothing to say.
    std::wstring notice() const {
        const std::lock_guard lock(state_->mutex);
        if (state_->busy && state_->refused) return L"前の操作の終わりを待っています";
        return state_->failure;
    }
    void forget() {
        const std::lock_guard lock(state_->mutex);
        state_->failure.clear();
        state_->refused = false;
    }
    bool wait(std::chrono::milliseconds most) const {
        std::unique_lock lock(state_->mutex);
        return state_->done.wait_for(lock, most, [this] { return !state_->busy; });
    }

private:
    struct State {
        State(Act act, std::function<void()> changed) : act(std::move(act)), changed(std::move(changed)) {}
        const Act act;
        const std::function<void()> changed;
        std::mutex mutex;
        std::condition_variable done;
        bool busy = false, refused = false;
        std::wstring failure;
    };
    static void run(std::shared_ptr<State> state, bool open, std::wstring path) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        bool succeeded = false;
        try {
            succeeded = state->act(open, path);
        } catch (...) { // Nothing about the path is written anywhere.
        }
        if (SUCCEEDED(com)) CoUninitialize();
        bool say = false;
        {
            const std::lock_guard lock(state->mutex);
            state->busy = false;
            if (!succeeded) state->failure = open ? L"開けませんでした" : L"フォルダーで表示できませんでした";
            say = !succeeded || state->refused; // The notice of a refused press goes away.
            state->refused = false;
        }
        state->done.notify_all();
        if (!say) return;
        try {
            state->changed();
        } catch (...) { // The host has gone.
        }
    }
    const std::shared_ptr<State> state_;
    const Start start_;
};
