#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cwchar>
#include <string>

// What is measured about a running plugin. Counting is a few additions per message; the job object and the
// processes are only read while somebody is looking.
namespace dx {
// The newest response times, for the average and the 95th percentile.
class PluginTimings {
public:
    static constexpr size_t kept = 64;
    void add(uint32_t microseconds) {
        values_[next_] = microseconds;
        next_ = (next_ + 1) % kept;
        count_ = std::min(count_ + 1, kept);
    }
    size_t count() const { return count_; }
    uint32_t average() const {
        uint64_t sum = 0;
        for (size_t i = 0; i < count_; ++i) sum += values_[i];
        return count_ ? static_cast<uint32_t>(sum / count_) : 0;
    }
    // Nearest rank: the smallest kept value that 95 of 100 are not above.
    uint32_t percentile95() const {
        if (!count_) return 0;
        auto sorted = values_;
        std::sort(sorted.begin(), sorted.begin() + count_);
        return sorted[(count_ * 95 + 99) / 100 - 1];
    }

private:
    std::array<uint32_t, kept> values_{};
    size_t next_{}, count_{};
};

// Counted by the host of one plugin process.
struct PluginTraffic {
    uint64_t sent{}, received{};
    uint32_t invalidations{};
    PluginTimings responses;
};

// Read from the plugin's job object.
struct PluginResources {
    uint64_t cpuTime{}; // 100 ns units, of every process the job has had.
    uint64_t memory{};  // Private bytes of the processes in it now.
    uint32_t processes{};
};

// One plugin as the settings show it. The counts go on across restarts until the app ends.
struct PluginUsage {
    std::wstring id;
    bool running{};
    double cpuPercent{};    // Of one processor, over the last sample.
    uint64_t memory{};
    uint32_t processes{};
    uint32_t averageMicroseconds{}, p95Microseconds{};
    uint64_t messages{};
    uint32_t timeouts{}, errors{}, starts{};
    uint64_t uptimeMs{};
    bool busy{};            // Kept a processor busy for a while, or asked to be redrawn far too often.
    std::wstring lastFailure; // Why the host last found it stopped. Empty if it has not; kept until the app ends.
};

// The two lines the settings show under a plugin that is turned on.
inline std::wstring describePluginUsage(const PluginUsage& usage, bool english = false) {
    wchar_t first[128]{}, second[160]{};
    if (!usage.running) std::swprintf(first, 128, english ? L"Not running" : L"実行していません");
    else if (!usage.memory) std::swprintf(first, 128, english ? L"Measuring" : L"計測中");
    else std::swprintf(first, 128, english ? L"%lsCPU %.1f%% (of one core) · Memory %.1f MB · Up %llu min" :
            L"%lsCPU %.1f%%（1 コア比） · メモリ %.1f MB · 稼働 %llu 分",
        !usage.busy ? L"" : english ? L"High load · " : L"高負荷 · ", usage.cpuPercent,
        static_cast<double>(usage.memory) / (1024 * 1024), static_cast<unsigned long long>(usage.uptimeMs / 60000));
    wchar_t answers[48]{};
    if (usage.p95Microseconds) std::swprintf(answers, 48, L"%.1f / P95 %.1f ms",
        usage.averageMicroseconds / 1000.0, usage.p95Microseconds / 1000.0);
    else std::swprintf(answers, 48, english ? L"not measured" : L"未計測"); // Nothing has been asked of it since it started.
    std::swprintf(second, 160, english ? L"Response %ls · Messages %llu · Starts %u · Timeouts %u · Errors %u" :
            L"応答 %ls · 通信 %llu · 起動 %u · 時間切れ %u · エラー %u", answers,
        static_cast<unsigned long long>(usage.messages), usage.starts, usage.timeouts, usage.errors);
    return std::wstring(first) + L"\n" + second;
}

// Watches the samples of one process for load that lasts. One or two busy samples are a plugin doing its work.
class PluginLoadWatch {
public:
    static constexpr double cpuPercent = 50;        // Of one processor.
    static constexpr double invalidationsPerSecond = 20;
    static constexpr int lasting = 5;               // Samples in a row.

    // The CPU that counts as busy. A capped plugin cannot use more than its share of the whole machine, which
    // on few processors is about half of one or less, so most of that share has to count.
    static double threshold(unsigned capPercent, unsigned processors) {
        return capPercent ? std::min(cpuPercent, 0.7 * capPercent * std::max(processors, 1u)) : cpuPercent;
    }

    explicit PluginLoadWatch(double cpu = cpuPercent) : cpu_(cpu) {}
    bool sample(double cpu, double invalidations) {
        run_ = cpu >= cpu_ || invalidations >= invalidationsPerSecond ? std::min(run_ + 1, lasting) : 0;
        return run_ >= lasting;
    }

private:
    double cpu_;
    int run_{};
};
} // namespace dx
