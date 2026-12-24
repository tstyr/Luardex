#pragma once
#include "core/common.h"
#include "services/spectrum_analyzer.h"
#include <memory>

namespace dx {
using SpectrumLevels = std::array<unsigned,5>;
struct WaveSample {
    WaveLevels levels{};
    bool muted{};
};

class AudioSpectrum {
public:
    ~AudioSpectrum() {finish(2000);}
    void setEnabled(bool enabled);
    SpectrumLevels levels() const;
    // Finer levels for the wave behind the media panel. Like levels(), they are of everything the default
    // output plays, not of the media app alone.
    void setWave(bool enabled);
    WaveSample wave() const;
    // Asks the worker to end, without waiting.
    void close();
    // Closes, and waits at most this long. False: a sound driver does not answer; the worker is left to itself.
    bool finish(DWORD milliseconds);

private:
    struct State;
    bool start();
    std::shared_ptr<State> state_; // Shared with the worker, which may outlive this object.
};
}
