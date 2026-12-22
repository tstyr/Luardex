#pragma once
#include "graphics/glass.h"
#include "services/spectrum_analyzer.h"

namespace dx::ui {
// A place where the wave steps back, so that what is written over it stays easy to read.
struct WaveCalm {
    RECT area{};
    float keep{1}; // Share of the lines' opacity left inside.
    int feather{1};
};
struct WaveStyle {
    COLORREF ink{};
    float line{},second{},fill{}; // Opacities, 0 to 1.
    float thickness{1};           // Pixels.
};

// Two smooth lines across the whole surface, with a faint fill under each. They stay in place and bend
// with the levels of the sound: low notes on the left, high notes on the right. Without sound they rest
// as a shallow curve that does not move.
class Wave {
public:
    // Brings the shape closer to the levels. The result depends on the time passed, not on how often it is called.
    void advance(double milliseconds,const WaveLevels& levels);
    void rest() { *this={}; }
    bool resting() const;
    // Distance of a line from the middle of the surface as a share of its height, up being positive.
    // x runs from 0 to 1; line is 0 or 1.
    float height(float x,int line) const;
    // Blends the wave over premultiplied pixels.
    void paint(const OverlayPixels& target,const WaveStyle& style,std::span<const WaveCalm> calm) const;
private:
    WaveLevels levels_{};
    double drift_{}; // Grows with the sound, so that nothing moves in silence.
};
}
