#pragma once

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>

namespace stopwatch {

// The clock is passed in so elapsed time and laps never depend on the drawing rate.
class Stopwatch {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Span = Clock::duration;

    struct Lap {
        unsigned long long number;
        Span split;
    };
    static constexpr std::size_t savedLaps = 5;

    bool running() const { return started_.has_value(); }
    bool hasRun() const { return running() || carried_ != Span{} || !laps_.empty(); }
    Span elapsed(Time now) const { return started_ ? carried_ + (now - *started_) : carried_; }
    const std::deque<Lap>& laps() const { return laps_; }

    void start(Time now) {
        if (!started_) started_ = now;
    }

    void pause(Time now) {
        carried_ = elapsed(now);
        started_.reset();
    }

    bool recordLap(Time now) {
        if (!running()) return false;
        const auto total = elapsed(now);
        laps_.push_front({++number_, total - lastLap_});
        lastLap_ = total;
        if (laps_.size() > savedLaps) laps_.pop_back();
        return true;
    }

    void reset() {
        started_.reset();
        carried_ = lastLap_ = Span{};
        number_ = 0;
        laps_.clear();
    }

private:
    std::optional<Time> started_;
    Span carried_{}, lastLap_{};
    unsigned long long number_ = 0;
    std::deque<Lap> laps_;
};

inline std::wstring twoDigits(long long value) {
    return (value < 10 ? L"0" : L"") + std::to_wstring(value);
}

// The display updates on whole seconds. Paused values and laps show hundredths of a second.
inline std::wstring timeText(Stopwatch::Span span, bool precise = false) {
    using namespace std::chrono;
    const auto seconds = duration_cast<std::chrono::seconds>(span).count();
    const auto hours = seconds / 3600;
    std::wstring text;
    if (hours) text = std::to_wstring(hours) + L":";
    text += twoDigits(seconds / 60 % 60) + L":" + twoDigits(seconds % 60);
    if (precise) text += L"." + twoDigits(duration_cast<milliseconds>(span).count() / 10 % 100);
    return text;
}

}
