#pragma once
// The timer itself, with the time passed in so that it can be tested without waiting. A phase that ends
// stops and offers the next one; nothing starts by itself.
#include <chrono>

class Pomodoro {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Span = std::chrono::milliseconds;

    bool running() const { return running_; }
    bool resting() const { return resting_; }
    int finished() const { return finished_; } // Work phases that ran to the end.
    Time end() const { return end_; }          // Meaningful while running.
    Span length() const { return resting_ ? rest_ : work_; }
    Span left(Time now) const {
        if (!running_) return left_;
        const auto span = std::chrono::duration_cast<Span>(end_ - now);
        return span > Span{} ? span : Span{};
    }
    // Takes effect at once on a phase that has not been started, and otherwise from the next one.
    void lengths(std::chrono::minutes work, std::chrono::minutes rest) {
        const bool untouched = !running_ && left_ == length();
        work_ = work;
        rest_ = rest;
        if (untouched) left_ = length();
    }
    void start(Time now) {
        if (running_) return;
        if (left_ <= Span{}) left_ = length();
        end_ = now + left_;
        running_ = true;
    }
    void pause(Time now) {
        if (!running_) return;
        left_ = left(now);
        running_ = false;
    }
    void reset() {
        running_ = false;
        left_ = length();
    }
    void skip() {
        resting_ = !resting_;
        reset();
    }
    // True when the running phase has just ended.
    bool advance(Time now) {
        if (!running_ || now < end_) return false;
        if (!resting_) ++finished_;
        skip();
        return true;
    }

private:
    Span work_ = std::chrono::minutes(25), rest_ = std::chrono::minutes(5), left_ = std::chrono::minutes(25);
    Time end_{};
    bool running_ = false, resting_ = false;
    int finished_ = 0;
};
