#pragma once
// The arithmetic behind the processor figure, apart from the calls to Windows so that it can be tested.
#include <optional>

struct CpuTimes {
    unsigned long long idle{}, kernel{}, user{}; // As GetSystemTimes gives them: kernel includes idle.
};

// The share of processor time that was not idle between the two readings, from 0 to 1. Nothing when no
// time has passed or the counters went backwards.
inline std::optional<double> cpuUsage(const CpuTimes& before, const CpuTimes& now) {
    if (now.idle < before.idle || now.kernel < before.kernel || now.user < before.user) return std::nullopt;
    const auto total = (now.kernel - before.kernel) + (now.user - before.user);
    const auto idle = now.idle - before.idle;
    if (!total || idle > total) return std::nullopt;
    return static_cast<double>(total - idle) / static_cast<double>(total);
}
