#pragma once
#include <algorithm>
#include <cstddef>
#include <deque>
#include <vector>

namespace dx {
// The portable build has no package identity, so it cannot rely on the change event and polls.
inline constexpr unsigned noticePollMs=1500, noticeQuietPollMs=10000, noticeRetryPollMs=12000;
inline constexpr unsigned noticeQuietAfterIdleMs=300000;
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
