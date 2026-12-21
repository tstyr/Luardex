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

// Reading the whole list took 5-6 s on Windows 11 Build 26300, but reading one notification by its ID
// took 0.12-0.16 s. If Windows hands out notification IDs in increasing order (not yet confirmed on
// Windows 11; --diagnose-notifications logs the gaps), the IDs just past the newest known one find a new
// notification quickly. The list read stays as the reconcile for removals and for anything this misses.
// Tiles and badges may take IDs too, so a short run of missing IDs is skipped before giving up.
class IdProbe {
public:
    static constexpr int missLimit=2, readLimit=6;
    explicit IdProbe(unsigned newest):newest_(newest){}
    bool more() const {return reads_<readLimit&&misses_<missLimit;}
    unsigned next() const {return newest_+static_cast<unsigned>(misses_)+1;}
    // Something exists at next(), a toast or not: the IDs after it are the ones to read.
    void found() {newest_=next();misses_=0;++reads_;}
    void missed() {++misses_;++reads_;}
    unsigned newest() const {return newest_;}
    int reads() const {return reads_;}
private:
    unsigned newest_{};
    int misses_{}, reads_{};
};
// Where the next probe starts after a full list read. A dismissed notification leaves its ID behind,
// so the start only moves forward. When the list found new notifications the ID read did not, the
// newest of them is where Windows is handing out IDs now, even if that is lower (an ID used again).
inline unsigned probeStartAfterList(unsigned current,unsigned newestListed,unsigned newestArrival) {
    return newestArrival?newestArrival:std::max(current,newestListed);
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
