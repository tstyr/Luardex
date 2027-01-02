#pragma once
// What is kept about the track that plays: its art, its colours, the levels and the wave (panels/media.cpp,
// panels/media_wave.cpp).
#include "core/common.h"
#include "desktop/widget_content.h"
#include "graphics/ambient_color.h"
#include "graphics/design.h"
#include "graphics/wave.h"
#include "services/audio_spectrum.h"
#include <array>
#include <gdiplus.h>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

namespace dx {

struct MediaUi {
    ComPtr<IStream> artStream;
    std::unique_ptr<Gdiplus::Bitmap> art;
    std::shared_ptr<const WidgetImage> widgetArt;
    unsigned long long widgetArtId{};
    AudioSpectrum spectrum;
    SpectrumLevels spectrumLevels{};
    bool spectrumActive{};
    long long second{-1};
    int measuredWidth{};
    std::wstring measuredTitle;
    // The shell is asked once per app; the panel repaints far more often than the players change.
    std::unordered_map<std::wstring,std::wstring> appNames;
    // The wave behind the media panel.
    ui::Wave wave;
    bool waveListening{},waveMoving{};
    unsigned waveFrames{};
    long long waveFrame{};
    COLORREF albumTint{CLR_INVALID};
    // The accent while album art lends it its colour. albumAccent: of the art that is loaded, none for a picture
    // without colour. ambientAccent: what the dark and the light theme use in place of their accent, readable on
    // their surfaces; CLR_INVALID while the accent is that of the settings. ambientFollows: the change under way, or
    // the last one, goes to the colour of the art. ambientFloor: the contrast kept on the way.
    std::optional<ui::Rgb> albumAccent;
    ui::AmbientColorTransition ambient;
    std::array<COLORREF,2> ambientAccent{CLR_INVALID,CLR_INVALID};
    bool ambientShown{},ambientFollows{};
    double ambientFloor{4.5};
};

} // namespace dx
