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
    // The history and every copy of it. False: something is still there, because another program has it open.
    // quiet: without a line in the log, for a later try.
    static bool eraseFile(const fs::path& file=location(),bool quiet=false);
    static bool stored(const fs::path& file=location()); // Whether eraseFile() would find anything.
};

// Requests and the in-memory history are protected by the caller's mutex. No file operation takes it.
// Only this worker touches the file, so a save already in flight always precedes a later erase.
class HistoryWriter {
public:
    using Save = std::function<bool(NoticeHistory&,const fs::path&)>;
    using Load = std::function<bool(NoticeHistory&,const fs::path&)>;
    HistoryWriter(std::mutex& mutex,NoticeHistory& history,std::function<void()> loaded,fs::path file={},Save save={},
        Load load={}) : mutex_(mutex),history_(history),loaded_(std::move(loaded)),file_(std::move(file)),
        save_(std::move(save)),loader_(std::move(load)) {}
    ~HistoryWriter(){finish();}
    // With the caller's mutex held. Turning it off erases the file; one that cannot be erased is tried again,
    // less and less often, and once more in finish().
    void enable(bool enabled);
    void eraseLeft();          // With the caller's mutex held, while it is off: what an earlier start left behind.
    void changed();            // With the caller's mutex held.
    void finish();             // Without that mutex. Drains the last change.
    // Without that mutex. Waits, at most for the limit, until no erase or save is left, and tries a failed
    // one once more. The writer stays in use. False: the file may not be up to date.
    bool wait(std::chrono::milliseconds limit);
    // Until the first new try to erase; doubled for each further one, up to eraseRetryLimit. Set before enable().
    std::chrono::milliseconds eraseRetry{1000};
    static constexpr std::chrono::milliseconds eraseRetryLimit{std::chrono::minutes(5)};
private:
    bool startThread();
    void run(std::stop_token stop);
    std::mutex& mutex_;
    NoticeHistory& history_;
    std::function<void()> loaded_;
    fs::path file_;
    Save save_;
    Load loader_;
    // busy_: a request was taken and its file operation is not over. retry_: the last save failed.
    // left_: the last erase failed, eraseTries_ times by now.
    bool enabled_{},load_{},dirty_{},erase_{},closed_{},busy_{},retry_{},left_{};
    unsigned eraseTries_{};
    std::condition_variable_any wake_,idle_;
    std::jthread thread_;
};
}
