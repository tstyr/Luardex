// The wave behind the media panel and the choice of the window that plays. None of it needs a window or a sound
// device; the capture only has to start and end, with or without one.
#include "graphics/wave.h"
#include "services/audio_spectrum.h"
#include "services/media_source.h"
#include "services/spectrum_analyzer.h"

#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {
using namespace dx;
using namespace dx::ui;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

std::unique_ptr<SpectrumAnalyzer> tone(float frequency, float amplitude, unsigned rate = 48000) {
    auto analyzer = std::make_unique<SpectrumAnalyzer>();
    for (int i = 0; i < 8192; ++i)
        analyzer->add(amplitude * std::sin(2 * std::numbers::pi_v<float> * frequency * static_cast<float>(i) / rate));
    return analyzer;
}

void checkSpectrum() {
    const auto silent = std::make_unique<SpectrumAnalyzer>();
    for (const float level : silent->wave(48000)) require(level == 0, "silence should have no level");
    for (const float level : silent->bands(48000)) require(level == 0, "silence should show no bar");
    for (const unsigned rate : {44100u, 48000u, 96000u})
        for (const float frequency : {110.f, 440.f, 1000.f, 4000.f, 9000.f}) {
            const auto levels = tone(frequency, .3f, rate)->wave(rate);
            const auto loudest = std::max_element(levels.begin(), levels.end()) - levels.begin();
            const float ratio = SpectrumAnalyzer::waveFrequency(loudest) / frequency;
            require(ratio > .85f && ratio < 1.18f, "a tone should be loudest in its own band");
            require(levels[loudest] > .5f, "a clear tone should be visible");
            const size_t distant = frequency < 1000 ? waveBands - 4 : 3;
            require(levels[distant] < .1f, "a tone should leave distant bands still");
        }
    // The relative shape survives a change of overall gain, without boosting signals below the noise floor.
    const auto loud = tone(1000, .5f)->wave(48000), quiet = tone(1000, .005f)->wave(48000);
    for (size_t band = 0; band < waveBands; ++band)
        require(std::abs(loud[band] - quiet[band]) < .02f, "overall gain should keep the same spectrum");
    const auto belowFloor = tone(1000, .000008f)->wave(48000);
    for (const float level : belowFloor) require(level == 0, "signals below the noise floor should stay hidden");
    // The bars of the top bar keep their scale: a tone of 0.3 is the sum of the Hann window's three bins.
    const auto bars = tone(1000, .3f)->bands(48000);
    const float expected = (20 * std::log10(.3f * std::sqrt(1.5f)) + 60) / 54;
    require(std::abs(bars[1] - expected) < .01f, "the top bar's middle band should keep its scale");
    require(bars[0] < .2f && bars[2] < .2f, "the other bands should stay low");
}

WaveLevels hump(size_t centre) {
    WaveLevels levels{};
    for (size_t i = 0; i < waveBands; ++i) {
        const float away = (static_cast<float>(i) - static_cast<float>(centre)) / 6;
        levels[i] = std::exp(-.5f * away * away);
    }
    return levels;
}

float swell(const Wave& wave, const Wave& still, float from, float to) {
    float most = 0;
    for (float x = from; x <= to; x += .005f)
        most = std::max(most, std::abs(wave.height(x) - still.height(x)));
    return most;
}

float peak(const Wave& wave, const Wave& still) {
    float best = -1, place = 0;
    for (float x = 0; x <= 1; x += .002f)
        if (const float raised = wave.height(x) - still.height(x); raised > best) { best = raised; place = x; }
    return place;
}

// The line is the spectrum itself: a note lifts it at its own place, by its own strength.
void checkShape() {
    const Wave still;
    float before = -1;
    for (const size_t band : {4u, 16u, 32u, 48u, 60u}) {
        Wave wave;
        wave.advance(250, hump(band));
        const float place = peak(wave, still);
        require(std::abs(place - static_cast<float>(band) / (waveBands - 1)) < .03f, "the line should peak where the note is");
        require(place > before, "higher notes should peak further to the right");
        before = place;
        for (float x = 0; x <= 1; x += .005f)
            require(wave.height(x) >= still.height(x) - 1e-5f, "sound should only lift the line");
    }
    WaveLevels two{};
    const auto low = hump(16), high = hump(48);
    for (size_t i = 0; i < waveBands; ++i) two[i] = low[i] * .4f + high[i] * .8f;
    Wave wave;
    for (int i = 0; i < 20; ++i) wave.advance(100, two);
    const auto raised = [&](float x) { return wave.height(x) - still.height(x); };
    require(std::abs(raised(48.f / 63) / raised(16.f / 63) - 2) < .1f, "a note twice as strong should lift the line twice as far");
    const Wave settled = wave;
    for (int i = 0; i < 50; ++i) wave.advance(100, two);
    require(swell(wave, settled, 0, 1) < .001f, "a steady sound should hold the line still");
}

void checkMotion() {
    const Wave still;
    require(still.resting(), "a new wave rests");
    Wave low, high;
    low.advance(200, hump(8));
    high.advance(200, hump(56));
    require(!low.resting(), "sound should move the wave");
    require(swell(low, still, 0, .3f) > 4 * swell(low, still, .7f, 1), "low notes should bend the left side");
    require(swell(high, still, .7f, 1) > 4 * swell(high, still, 0, .3f), "high notes should bend the right side");
    // The same time in few or many steps gives the same picture, whatever the refresh rate.
    Wave coarse, fine;
    for (int i = 0; i < 12; ++i) coarse.advance(1000 / 60., hump(24));
    for (int i = 0; i < 48; ++i) fine.advance(1000 / 240., hump(24));
    require(swell(coarse, fine, 0, 1) < .01f, "the shape should depend on time, not on the frame rate");
    // It falls slower than it rises, and comes to a complete stop.
    Wave falling = low;
    falling.advance(100, {});
    require(swell(falling, still, 0, 1) > .4f * swell(low, still, 0, 1), "the wave should die away gently");
    int steps = 0;
    while (!falling.resting() && steps < 500) { falling.advance(16, {}); ++steps; }
    require(falling.resting() && steps < 200, "without sound the wave should stop within three seconds");
    // Smooth and connected from edge to edge, inside the panel.
    WaveLevels full;
    full.fill(1);
    Wave loud;
    loud.advance(250, full);
    float before = loud.height(0);
    for (float x = .002f; x <= 1; x += .002f) {
        const float now = loud.height(x);
        require(std::abs(now - before) < .04f, "the line should have no jump");
        require(now > 0 && now < 1 && still.height(x) > 0, "the line should stay inside the panel");
        before = now;
    }
}

void checkPaint() {
    constexpr int w = 400, h = 200, gap = 7;
    const std::vector<DWORD> under(static_cast<size_t>(w + gap) * h, 0xFFE0E0E0);
    WaveLevels levels;
    levels.fill(.8f);
    Wave wave;
    wave.advance(250, levels);
    const WaveStyle style{RGB(0, 0, 0), .20f, .075f, 1.5f};
    const auto paint = [&](std::span<const WaveCalm> calm) {
        auto pixels = under;
        wave.paint({pixels.data(), w + gap, {w, h, 26}}, style, calm);
        return pixels;
    };
    const auto plain = paint({});
    const auto darkness = [](DWORD pixel) { return 0xE0 - static_cast<int>(pixel & 0xFF); };
    int most = 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w + gap; ++x) {
        const auto pixel = plain[static_cast<size_t>(y) * (w + gap) + x];
        require(pixel >> 24 == 0xFF, "an opaque surface should stay opaque");
        if (x >= w) require(pixel == 0xFFE0E0E0, "nothing should be drawn past the surface");
        most = std::max(most, darkness(pixel));
    }
    require(plain[0] == 0xFFE0E0E0 && plain[static_cast<size_t>(h - 1) * (w + gap) + w - 1] == 0xFFE0E0E0,
        "the rounded corners should be left out");
    require(most > 0xE0 * .12 && most < 0xE0 * .34, "the wave should be visible but faint");
    for (int x = 0; x < w; ++x) {
        int column = 0;
        for (int y = 0; y < h; ++y) column = std::max(column, darkness(plain[static_cast<size_t>(y) * (w + gap) + x]));
        require(column > 0, "the wave should reach from edge to edge");
    }
    const std::array<WaveCalm, 1> calm{{{{100, 50, 300, 150}, .4f, 10}}};
    const auto quiet = paint(calm);
    int inside = 0, insidePlain = 0;
    for (int y = 50; y < 150; ++y) for (int x = 100; x < 300; ++x) {
        const size_t at = static_cast<size_t>(y) * (w + gap) + x;
        inside = std::max(inside, darkness(quiet[at]));
        insidePlain = std::max(insidePlain, darkness(plain[at]));
    }
    require(inside < insidePlain * .65f, "the line should step back behind text");
    require(quiet[static_cast<size_t>(180) * (w + gap) + 60] == plain[static_cast<size_t>(180) * (w + gap) + 60],
        "the rest of the wave should stay as it is");
    wave.rest(); // The mute path clears the existing line and fill at once.
    require(paint({}) == under, "a resting wave should leave no line or fill on the panel");
}

void checkSource() {
    require(mediaSourceRank(L"", L"", L"", L"") == 0, "without a session no window fits");
    require(mediaSourceRank(L"Spotify.exe", L"", L"", L"spotify.EXE") == 2, "a desktop app is known by its file name");
    require(mediaSourceRank(L"Vendor.Music_1!App", L"vendor.music_1!app", L"", L"ApplicationFrameHost.exe") == 3,
        "a window with the app's own ID fits best");
    require(mediaSourceRank(L"Vendor.Music_1!App", L"", L"Vendor.Music_1!App", L"Music.exe") == 2, "a packaged process fits");
    require(mediaSourceRank(L"Chrome", L"Chrome.UserData.Profile1", L"", L"chrome.exe") == 1, "a browser profile fits loosely");
    require(mediaSourceRank(L"Chrome", L"Chrome._crx_abcdef", L"", L"chrome.exe") == 0, "an installed web app is not the browser");
    require(mediaSourceRank(L"Chrome", L"ChromeOther", L"", L"other.exe") == 0, "a longer name is another app");
    require(mediaSourceRank(L"Spotify.exe", L"", L"", L"notepad.exe") == 0, "another program does not fit");
}

void checkCapture() {
    AudioSpectrum capture;
    require(capture.finish(0), "without a worker there is nothing to wait for");
    capture.setWave(false);
    capture.setEnabled(false);
    require(capture.finish(0), "turning off should not start a worker");
    for (int turn = 0; turn < 2; ++turn) {
        capture.setEnabled(true);
        capture.setWave(true);
        Sleep(120);
        capture.setEnabled(false);
        capture.close();
        require(capture.finish(5000), "the worker should end when it is asked to");
        require(capture.levels() == SpectrumLevels{} && capture.wave().levels == WaveLevels{},
            "nothing should be left of an ended capture");
    }
}
}

int main() {
    checkCapture();
    checkSpectrum();
    checkShape();
    checkMotion();
    checkPaint();
    checkSource();
    std::puts("media panel checks passed");
}
