#pragma once
// Frequency levels of captured sound: three broad bands for the bars on the top bar, and a finer set for
// the wave behind the media panel. Both come from the same samples.
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <numbers>

namespace dx {
inline constexpr size_t waveBands=64;
// From low to high frequencies, evenly spaced by pitch. 0 is silence and 1 is loud.
using WaveLevels=std::array<float,waveBands>;

class SpectrumAnalyzer {
public:
    void add(float sample) {
        samples_[next_]=sample;
        next_=(next_+1)%history;
    }
    std::array<float,3> bands(unsigned sampleRate) const {
        constexpr size_t count=1024;
        const auto transform=spectrum<count>();
        std::array<float,3> energy{};
        for(size_t bin=1;bin<count/2;++bin){
            const auto frequency=bin*sampleRate/count;
            if(frequency<45||frequency>10000)continue;
            const size_t band=frequency<320?0:frequency<1800?1:2;
            energy[band]+=std::norm(transform[bin]);
        }
        for(auto& band:energy){
            const auto amplitude=std::sqrt(band)*(4.f/count);
            band=amplitude<.001f?0.f:std::clamp((20.f*std::log10(amplitude)+60.f)/54.f,0.f,1.f);
        }
        return energy;
    }
    // Uses a longer window than bands(): 1024 samples cannot tell the low bands from one another.
    WaveLevels wave(unsigned sampleRate) const {
        WaveLevels result{};
        if(!sampleRate)return result;
        const auto transform=spectrum<history>();
        const float binWidth=static_cast<float>(sampleRate)/history;
        for(size_t i=0;i<waveBands;++i){
            const float centre=waveFrequency(i);
            // A band narrower than a bin takes one bin's width around its centre, so that neighbours differ smoothly.
            const float reach=std::max(centre*(waveStep()-1),binWidth)/2;
            const float low=(centre-reach)/binWidth+.5f,high=(centre+reach)/binWidth+.5f; // Bin b covers b to b+1.
            float energy{};
            for(size_t bin=std::max<size_t>(1,static_cast<size_t>(low));bin<history/2&&static_cast<float>(bin)<high;++bin)
                energy+=std::norm(transform[bin])*
                    (std::min(high,static_cast<float>(bin+1))-std::max(low,static_cast<float>(bin)));
            const float amplitude=std::sqrt(std::max(0.f,energy))*(4.f/history);
            if(amplitude<.0003f)continue;
            // Music loses level towards high notes. A fixed slope keeps the right half visible without
            // following the loudness, so quiet music stays small.
            const float tilt=3.f*std::max(0.f,std::log2(centre/200.f));
            const float level=std::clamp((20.f*std::log10(amplitude)+tilt+60.f)/50.f,0.f,1.f);
            result[i]=level*std::sqrt(level); // Sets the loud notes apart from the rest.
        }
        return result;
    }
    static float waveFrequency(size_t band) { return waveLow*std::pow(waveStep(),static_cast<float>(band)+.5f); }

private:
    static constexpr size_t history=4096;
    static constexpr float waveLow=40.f,waveHigh=10000.f;
    static float waveStep() {
        static const float step=std::pow(waveHigh/waveLow,1.f/waveBands);
        return step;
    }
    // The transform of the latest Count samples under a Hann window.
    template<size_t Count>
    std::array<std::complex<float>,Count> spectrum() const {
        static_assert(Count<=history&&(Count&(Count-1))==0);
        static const auto weights=[] {
            std::array<float,Count> window{};
            for(size_t i=0;i<Count;++i)
                window[i]=.5f-.5f*std::cos(2.f*std::numbers::pi_v<float>*i/(Count-1));
            return window;
        }();
        std::array<std::complex<float>,Count> transform{};
        // Load windowed samples into bit-reversed order for the in-place FFT.
        for(size_t i=0,reversed=0;i<Count;++i){
            transform[reversed]=samples_[(next_+history-Count+i)%history]*weights[i];
            size_t bit=Count/2;
            while(bit&&(reversed&bit)){reversed^=bit;bit>>=1;}
            reversed^=bit;
        }
        for(size_t length=2;length<=Count;length*=2){
            const auto rotation=std::polar(1.f,-2.f*std::numbers::pi_v<float>/length);
            for(size_t base=0;base<Count;base+=length){
                std::complex<float> phase{1.f};
                for(size_t i=0;i<length/2;++i){
                    auto& low=transform[base+i];
                    auto& high=transform[base+i+length/2];
                    const auto product=high*phase;
                    high=low-product;
                    low+=product;
                    phase*=rotation;
                }
            }
        }
        return transform;
    }
    std::array<float,history> samples_{};
    size_t next_{};
};
}
