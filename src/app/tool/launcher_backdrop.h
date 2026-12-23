#pragma once

#include "core/common.h"

#include <memory>
#include <vector>

// What lies behind the launcher that covers the screen: the wallpaper, tiny, blurred and toned with the
// colours of the theme until text can be read on any part of it.
namespace dx::launcher {

// The longer side of the picture that is decoded and blurred. Everything larger is made from it.
inline constexpr int backdropSide = 160;
// Text on the picture, and on the plate that a pressed tile lays over it, keeps this contrast (WCAG).
inline constexpr double backdropContrast = 4.5;
// How much of the text colour that plate adds (App::launcherFace at its strongest).
inline constexpr double backdropPlate = .11;

struct BackdropTone {
    COLORREF base{}, text{};
};
// Pixels are 0x00RRGGBB, top row first, as in a DIB.
using BackdropPixels = std::vector<DWORD>;

// The size of the tiny picture for a screen of that shape.
SIZE backdropSmallSize(SIZE screen);
// The least contrast that text has on a colour of the picture: on the colour itself and under the plate.
double backdropContrastOn(const BackdropTone& tone, COLORREF pixel);
// One colour of the picture, moved towards the base colour until text can be read on it.
COLORREF backdropReadable(const BackdropTone& tone, COLORREF pixel);
// Blurs in place, as far as hides every detail of the wallpaper.
void blurBackdrop(BackdropPixels& pixels, int width, int height);
// Dims the picture for a dark theme, or lightens it for a light one, as a whole: what is brighter than its
// surroundings stays brighter. Then every colour is made readable.
void toneBackdrop(BackdropPixels& pixels, const BackdropTone& tone);
// Fills `out` (width × height) from the tiny picture with a smooth curve through its pixels and a little
// noise, which keeps the slow gradients from showing as bands. The noise never costs the contrast.
void spreadBackdrop(const BackdropPixels& tiny, int smallWidth, int smallHeight, DWORD* out, int width, int height,
    const BackdropTone& tone);

// Makes the picture on a thread of its own and tells the owner when it is there. The tiny blurred picture of
// the last wallpaper is kept (64 KB), the large one belongs to whoever takes it.
class Backdrop {
public:
    struct Request {
        std::wstring file;   // The wallpaper of the app; empty asks Windows for its own.
        SIZE size{};         // Of the screen, in pixels.
        BackdropTone tone;
    };
    struct Picture {
        HBITMAP bitmap{};    // Owned by the caller from here on.
        DWORD* pixels{};
        SIZE size{};
    };
    Backdrop();
    ~Backdrop();
    Backdrop(const Backdrop&) = delete;
    Backdrop& operator=(const Backdrop&) = delete;
    // The owner gets `message` with the number of the request in wParam, also when there is no picture.
    void attach(HWND owner, UINT message);
    // Replaces a request that is still waiting. Returns its number, or 0 when no thread could be started.
    unsigned request(Request request);
    // The picture of that request, once; nothing if it failed or a later request has replaced it.
    Picture take(unsigned number);
    // Forgets what was asked for and frees a picture that nobody took.
    void cancel();

private:
    struct State;
    std::shared_ptr<State> state_;
};
}
