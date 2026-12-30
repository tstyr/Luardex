#pragma once
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace dx {
// One queue per open pane. Only a wake-up crosses the window message queue.
// A posted message may be discarded on shutdown or arrive after the next pane opens.
class WallpaperUpdates {
    std::mutex mutex_;
    std::optional<std::wstring> pending_;
    bool closed_{};
public:
    // post must be asynchronous. The shell query itself runs outside this lock.
    template<class Post> bool publish(std::wstring path, Post post) {
        std::lock_guard lock(mutex_);
        if (closed_) return false;
        const bool posted = pending_.has_value();
        pending_ = std::move(path);
        if (posted || post()) return true;
        pending_.reset();
        return false;
    }
    std::optional<std::wstring> take() {
        std::lock_guard lock(mutex_);
        return std::exchange(pending_, std::nullopt);
    }
    void close() {
        std::lock_guard lock(mutex_);
        closed_ = true;
        pending_.reset();
    }
};
}
