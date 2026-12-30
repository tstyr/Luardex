// The wave behind the media panel. It is part of the material layer, under the keyed content, so its faint
// line blends with the glass. It follows the sound that the default output plays, which Windows offers only
// as a whole: another app's sound moves it too.
#include "app/app.h"

namespace dx {
// The sound is captured only while the panel is open and something plays. After that the wave settles and
// the frames stop.
void App::updateWaveActivity() {
    const bool open=waveShown()&&requestedPanel==Panel::media&&dropdownGlass&&!full;
    const bool moving=open&&animationsEnabled();
    const bool listen=moving&&snapshot.media.playing;
    if(listen!=waveListening){
        waveListening=listen;
        spectrum.setWave(listen);
    }
    if(!moving){
        waveMoving=false;
        // While the panel fades out, the wave keeps its last shape.
        if(wave.resting()||(waveShown()&&!open))return;
        wave.rest();
        dropdownSurface.refreshOverlay(); // Also after closing: reopened unchanged, the surface shows its old pixels.
        return;
    }
    if(!waveMoving&&(listen||!wave.resting())){
        waveMoving=true;
        waveFrame=0;waveFrames=0;
        scheduleFrame();
    }
}

void App::animateWave(long long now) {
    if(!waveMoving)return;
    // The levels change about 30 times a second and the line eases towards them, so 50 to 75 pictures a second
    // are enough. Every nth frame keeps them even at higher refresh rates.
    const unsigned every=std::max(1u,(displayHz+30)/60);
    if(waveFrames++%every)return;
    const auto sample=waveListening?spectrum.wave():WaveSample{};
    if(sample.muted){
        waveFrame=0;
        if(!wave.resting()){
            wave.rest();
            if(!dropdownSurface.refreshOverlay())waveMoving=false;
        }
        return;
    }
    // The wave holds still while the panel itself moves, which needs the whole frame.
    if(dropdownVisual.motion.started){waveFrame=0;return;}
    const bool wasResting=wave.resting();
    if(waveFrame)wave.advance(1000.0*(now-waveFrame)/motionFrequency,sample.levels);
    waveFrame=now;
    if(!waveListening&&wave.resting())waveMoving=false;
    if(wasResting&&wave.resting())return;
    if(!dropdownSurface.refreshOverlay())waveMoving=false;
}

void App::paintWave(const ui::OverlayPixels& target) const {
    const bool light=lightTheme();
    // While the accent follows the album art, the line takes half of that colour, so the wave is of the music too.
    const auto ink=[&](COLORREF plain){return ambientShown?ui::mix(plain,palette().accent,.5):plain;};
    const auto style=light?ui::WaveStyle{ink(RGB(88,94,104)),.25f,.075f,p(100)/100.f*1.75f}:
        ui::WaveStyle{ink(RGB(226,230,238)),.29f,.07f,p(100)/100.f*1.75f};
    const auto box=[&](int left,int top,int right,int bottom){return RECT{p(left),p(top),p(right),p(bottom)};};
    const std::array<ui::WaveCalm,3> calm{{
        {box(112,20,388,84),.45f,p(26)},                                      // Title and artist.
        {box(126,108,280,152),.55f,p(22)},                                    // Playback buttons.
        {box(18,mediaTimelineTop+2,388,mediaTimelineTop+30),.6f,p(14)}}};     // Times and seek bar.
    wave.paint(target,style,calm);
}
} // namespace dx
