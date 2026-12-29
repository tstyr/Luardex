#pragma once
#include "core/common.h"
#include <functional>
#include <memory>
#include <optional>

namespace dx::ui {

// Moves pictures in front of a window with the compositor of the desktop: each frame hands over a few numbers
// and the graphics card does the rest, also at the full size of the screen. This process holds neither a
// graphics device nor the pictures. The stage lets the pointer through and lies just above its owner, which
// takes its final look underneath while the pictures move.
//
// Every call can fail, for instance where the compositor cannot be reached. The caller then closes the stage and
// shows the final look at once, as it does when motion is off. It also closes the stage when the display or its
// scale changes, since the pictures keep their size. A stage belongs to the thread that opened it.
class MotionStage {
public:
    // Where a layer is. x and y are pixels from the top left of the stage to that of the layer at scale 1;
    // the scale leaves the point at `anchor` (a share of the layer's size) in its place.
    struct Pose {
        double x{}, y{}, scaleX{1}, scaleY{1}, opacity{1};
        double anchorX{.5}, anchorY{.5};
    };
    using Paint = std::function<bool(HDC dc, DWORD* pixels, int width, int height)>;

    MotionStage();
    MotionStage(const MotionStage&) = delete;
    MotionStage& operator=(const MotionStage&) = delete;
    ~MotionStage();

    // bounds: the part of the screen that the pictures can cover. An open stage is emptied and moved there.
    bool open(HWND owner, const RECT& bounds);
    // Adds a picture above the others and returns its number, or -1. paint fills premultiplied pixels, top row
    // first, that start out transparent; nothing is shown before commit().
    int add(int width, int height, const Paint& paint, const Pose& pose = {});
    // The part of the stage, in its pixels, outside of which the layer is not shown. Stays as the layer moves.
    bool clip(int layer, const std::optional<RECT>& area);
    bool place(int layer, const Pose& pose);
    bool remove(int layer);
    // Shows all changes since the last commit in one frame. When it fails, also because a place() before it did
    // or the owner is gone, the stage is closed.
    bool commit();
    bool active() const;
    RECT bounds() const;
    void close();

private:
    struct State;
    std::unique_ptr<State> state_;
};

// Shows a finished picture in a window that has no surface of its own (WS_EX_NOREDIRECTIONBITMAP). A child window of
// Explorer's desktop needs this: Windows does not show what UpdateLayeredWindow gives to one. Like the stage it holds
// no graphics device. A new picture takes the place of the old one in one step.
class WindowPicture {
public:
    WindowPicture();
    WindowPicture(const WindowPicture&) = delete;
    WindowPicture& operator=(const WindowPicture&) = delete;
    ~WindowPicture();
    // dc: premultiplied pixels. The first call for a window connects to it. False when the picture is not shown.
    bool show(HWND window, HDC dc, SIZE size, BYTE opacity);
    void close(); // Before the window goes.

private:
    struct State;
    std::unique_ptr<State> state_;
};

// Finds the premultiplied picture that draw() makes on nothing. GDI leaves no transparency behind, so it draws
// once over black and once over white: where the two differ, what lies under shows through. draw is told the
// colour under it, for the text that has to know. False when memory or a drawing surface is missing.
bool paintTransparent(DWORD* pixels, int width, int height, const std::function<void(HDC dc, COLORREF under)>& draw);
// One pixel of it, from the two drawings (0x00RRGGBB as in a DIB).
constexpr DWORD transparentPixel(DWORD onBlack, DWORD onWhite) {
    const int r = static_cast<int>(onWhite >> 16 & 255) - static_cast<int>(onBlack >> 16 & 255);
    const int g = static_cast<int>(onWhite >> 8 & 255) - static_cast<int>(onBlack >> 8 & 255);
    const int b = static_cast<int>(onWhite & 255) - static_cast<int>(onBlack & 255);
    const int through = std::clamp(std::min({r, g, b}), 0, 255);
    const DWORD alpha = static_cast<DWORD>(255 - through);
    const auto held = [alpha](DWORD channel) { return std::min(channel & 255, alpha); };
    return alpha << 24 | held(onBlack >> 16) << 16 | held(onBlack >> 8) << 8 | held(onBlack);
}
}
