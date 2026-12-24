#pragma once

#include "core/common.h"

#include <memory>
#include <optional>
#include <vector>

// What lies behind the launcher that covers the screen: the wallpaper, tiny, blurred and toned with the
// colours of the theme until text can be read on any part of it.
namespace dx::launcher {

// The longer side of the picture that is decoded and blurred. Everything larger is made from it.
inline constexpr int backdropSide = 160;
// Text on the picture, and on the plate that a pressed tile lays over it, keeps this contrast (WCAG).
inline constexpr double backdropContrast = 4.5;
// A dot that stands for a page keeps this contrast with what it lies on (WCAG, parts of controls).
inline constexpr double dotContrast = 3.;
// How much of the text colour that plate adds (App::launcherFace at its strongest).
inline constexpr double backdropPlate = .11;
// How much of the text colour, and in a light theme of white, the search field lays over what is behind it.
inline constexpr double fieldTint = .085, fieldTintLight = .5;
// A card on the picture (a folder, the results of a search) has the colour of the picture, this far on its way
// to that of the theme. In a dark theme it is then a little brighter, by a part of the text colour.
inline constexpr double cardBase = .5, cardTint = .05, cardBaseLight = .72;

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
// The colour of a dot for a page that is not on screen: `amount` of the way from what lies under it to the
// text, and further where that would not tell it from the ground.
COLORREF backdropDot(COLORREF under, COLORREF text, double amount);
// Where the picture comes from, in the order in which it is tried. A video that the app shows is the
// wallpaper; otherwise the picture that Windows shows now, which the user may have changed since the app set
// one, and the picture of the app only where that one cannot be had. `system` is empty for a desktop of one
// colour, which has no picture, and nothing where Windows did not answer.
std::vector<std::wstring> backdropSources(const std::wstring& video, const std::optional<std::wstring>& system, const std::wstring& chosen);
// Blurs in place, as far as hides every detail of the wallpaper.
void blurBackdrop(BackdropPixels& pixels, int width, int height);
// Dims the picture for a dark theme, or lightens it for a light one, as a whole: what is brighter than its
// surroundings stays brighter. Then every colour is made readable.
void toneBackdrop(BackdropPixels& pixels, const BackdropTone& tone);
// Fills `out` (width × height) from the tiny picture with a smooth curve through its pixels and a little
// noise, which keeps the slow gradients from showing as bands. The noise never costs the contrast.
void spreadBackdrop(const BackdropPixels& tiny, int smallWidth, int smallHeight, DWORD* out, int width, int height,
    const BackdropTone& tone);

// Why a request ended without a picture. The owner writes it to the log; the thread writes nothing.
enum class BackdropTrouble { none, noWallpaper, unreadable, noBitmap, failed };

// Makes the picture on a thread of its own and tells the owner when it is there. The tiny blurred picture of
// the last wallpaper is kept (64 KB), the large one belongs to whoever takes it.
class Backdrop {
public:
    struct Request {
        std::wstring video;  // The video that the app shows on the desktop, if any.
        std::wstring chosen; // The picture set in the app: used where that of Windows cannot be had.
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
    // The owner gets `message` with the number of the request in wParam, also when there is no picture; lParam
    // is then a BackdropTrouble that says why.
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
