#pragma once
#include "services/services.h"
#include <condition_variable>
#include <functional>
#include <thread>

namespace dx {
struct NoticeHistory {
    std::deque<Notice> entries;
    std::vector<std::pair<unsigned,long long>> ignored;
    bool unreadable{}; // load() found a file it could not read.
    static fs::path location();
    bool load(const fs::path& file=location());
    bool save(const fs::path& file=location());
    bool accept(const Notice& notice) const;
    void remove(const std::vector<NoticeKey>& keys);
    void prune();
    static void eraseFile(const fs::path& file=location());
};

// Requests and the in-memory history are protected by the caller's mutex. No file operation takes it.
// Only this worker touches the file, so a save already in flight always precedes a later erase.
class HistoryWriter {
public:
    using Save = std::function<bool(NoticeHistory&,const fs::path&)>;
    HistoryWriter(std::mutex& mutex,NoticeHistory& history,std::function<void()> loaded,fs::path file={},Save save={})
        : mutex_(mutex),history_(history),loaded_(std::move(loaded)),file_(std::move(file)),save_(std::move(save)) {}
    ~HistoryWriter(){finish();}
    void enable(bool enabled); // With the caller's mutex held.
    void changed();            // With the caller's mutex held.
    void finish();             // Without that mutex. Drains the last change.
private:
    void run(std::stop_token stop);
    std::mutex& mutex_;
    NoticeHistory& history_;
    std::function<void()> loaded_;
    fs::path file_;
    Save save_;
    bool enabled_{},load_{},dirty_{},erase_{},closed_{};
    std::condition_variable_any wake_;
    std::jthread thread_;
};
}
