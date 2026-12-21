#pragma once
#include <algorithm>
#include <cstddef>
#include <deque>
#include <vector>

namespace dx {
// The portable build has no package identity, so it cannot rely on the change event and polls.
inline constexpr unsigned noticePollMs=1500, noticeQuietPollMs=10000, noticeRetryPollMs=12000;
inline constexpr unsigned noticeQuietAfterIdleMs=300000;

// A slow foreground read may be followed by one waiting poll. Background and
// error backoffs are still measured from the last read that actually started.
class NoticePollSchedule {
public:
    bool due(unsigned long long now, unsigned interval, bool reading) {
        const bool elapsed = !started_ || now - started_ + noticePollMs / 4 >= interval;
        if (reading) pending_ = elapsed && interval == noticePollMs;
        return elapsed && !reading;
    }
    void started(unsigned long long now) { started_ = now; pending_ = false; }
    bool finish(bool mayRetry) {
        const bool again = pending_ && mayRetry;
        pending_ = false;
        return again;
    }

private:
    unsigned long long started_{};
    bool pending_{};
};
// The interval between two reads. It grows while nobody can see a banner, and after a failed read.
inline unsigned noticePollInterval(unsigned long long idleMs,bool hidden,bool failed) {
    if(failed)return noticeRetryPollMs;
    return hidden||idleMs>=noticeQuietAfterIdleMs?noticeQuietPollMs:noticePollMs;
}

struct LatencySummary {
    std::size_t count{};
    long long median{}, p95{}, max{};
};
// Latencies of the last banners, in milliseconds. Only numbers are kept, never notification content.
class LatencyWindow {
public:
    static constexpr std::size_t capacity=100;
    void add(long long ms) {
        values_.push_back(std::max(0LL,ms));
        if(values_.size()>capacity)values_.pop_front();
    }
    LatencySummary summary() const {
        if(values_.empty())return {};
        std::vector<long long> sorted(values_.begin(),values_.end());
        std::sort(sorted.begin(),sorted.end());
        const auto rank=[&](std::size_t percent){return sorted[(sorted.size()*percent+99)/100-1];};
        return {sorted.size(),rank(50),rank(95),sorted.back()};
    }
private:
    std::deque<long long> values_;
};
}
