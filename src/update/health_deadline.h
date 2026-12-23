#pragma once
#include <algorithm>
#include <cstdint>

namespace dx::update {
// One deadline for the start-up signal and the window reply, in GetTickCount64 milliseconds.
struct HealthDeadline {
    std::uint64_t end;

    constexpr unsigned replyTimeout(std::uint64_t now) const {
        if (now >= end) return 0;
        return static_cast<unsigned>(std::min<std::uint64_t>(5000, end - now));
    }
    constexpr bool onTime(std::uint64_t now) const { return now <= end; }
};
}
