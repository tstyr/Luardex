#pragma once
#include "core/common.h"
#include "services/spectrum_analyzer.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace dx {
using SpectrumLevels = std::array<unsigned,5>;
struct WaveSample {
    WaveLevels levels{};
    bool muted{};
};

class AudioSpectrum {
public:
    ~AudioSpectrum();
    void setEnabled(bool enabled);
    SpectrumLevels levels() const;
    // Finer levels for the wave behind the media panel. Like levels(), they are of everything the default
    // output plays, not of the media app alone.
    void setWave(bool enabled);
    WaveSample wave() const;

private:
    void read(std::stop_token stop);
    void wake(bool start);
    HANDLE wake_{};
    std::atomic<bool> enabled_{},wanted_{};
    std::atomic<unsigned> levels_{};
    mutable std::mutex lock_;
    WaveSample wave_{};
    std::jthread worker_;
};
}
