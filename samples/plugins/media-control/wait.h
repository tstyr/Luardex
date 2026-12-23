#pragma once
#include <winrt/Windows.Foundation.h>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <stop_token>

// Waits for a WinRT call, for no longer than the limit and no longer than until a stop is requested. The
// call's own wait_for cannot be used in steps: it takes the completion handler, which can only be set once.
// False when the call did not complete successfully; it is cancelled when it was still running.
template <typename Operation>
bool finished(Operation const& operation, std::stop_token const& stop,
    std::chrono::milliseconds limit = std::chrono::seconds(3)) {
    struct Done {
        std::mutex mutex;
        std::condition_variable_any wake;
        bool done = false;
    };
    // Shared: the handler can run after this function has given up.
    const auto state = std::make_shared<Done>();
    operation.Completed([state](auto&&, auto&&) {
        {
            const std::lock_guard lock(state->mutex);
            state->done = true;
        }
        state->wake.notify_all();
    });
    std::unique_lock lock(state->mutex);
    if (!state->wake.wait_for(lock, stop, limit, [&] { return state->done; })) {
        operation.Cancel();
        return false;
    }
    return operation.Status() == winrt::Windows::Foundation::AsyncStatus::Completed;
}
