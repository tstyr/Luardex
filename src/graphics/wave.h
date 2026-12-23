#pragma once
#include "graphics/glass.h"
#include "services/spectrum_analyzer.h"

namespace dx::ui {
// A place where the wave steps back, so that what is written over it stays easy to read.
struct WaveCalm {
    RECT area{};
    float keep{1}; // Share of the line's opacity left inside.
    int feather{1};
};
struct WaveStyle {
    COLORREF ink{};
    float line{},fill{}; // Opacities, 0 to 1.
    float thickness{1};   // Pixels.
};

// The spectrum of the sound as one smooth line across the whole surface, with a faint fill under it: low
// notes on the left, high notes on the right, and the louder a note, the higher the line above it. Without
// sound it rests near the bottom as a shallow curve that does not move.
class Wave {
public:
    // Brings the shape closer to the levels. The result depends on the time passed, not on how often it is called.
    void advance(double milliseconds,const WaveLevels& levels);
    void rest() { *this={}; }
    bool resting() const;
    // How far the line is above the bottom of the surface, as a share of the surface's height. x runs from 0 to 1.
    float height(float x) const;
    // Blends the wave over premultiplied pixels.
    void paint(const OverlayPixels& target,const WaveStyle& style,std::span<const WaveCalm> calm) const;
private:
    WaveLevels levels_{};
};
}
