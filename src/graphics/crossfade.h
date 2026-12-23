#pragma once
#include "core/common.h"

namespace dx::ui {

// A still image of a window, shown above it while the window redraws underneath and then faded out.
class Crossfade {
public:
    Crossfade() = default;
    Crossfade(const Crossfade&) = delete;
    Crossfade& operator=(const Crossfade&) = delete;
    ~Crossfade();
    // Copies what the window shows now, inside its rounded shape. While an earlier image is still
    // fading, the new image is that blend, so a second change does not jump back.
    bool capture(HWND window, int radius);
    // Shows the image above the window at the given opacity (0..1), at the window's current position.
    bool show(double opacity);
    bool active() const { return pixels_ != nullptr; }
    // Removes everything outside `area` (in the window) from the image, so that only that part fades.
    void limit(const RECT& area);
    // Removes the image and frees its memory.
    void reset();

private:
    void releaseBitmap();
    HWND window_{}, owner_{};
    HDC dc_{};
    HBITMAP bitmap_{};
    HGDIOBJ previous_{};
    DWORD* pixels_{};
    int width_{}, height_{};
    double opacity_{1};
};

}
