#include "graphics/crossfade.h"
#include "graphics/glass.h"
#include <vector>

namespace dx::ui {
namespace {
constexpr wchar_t imageClass[] = L"DesktopExtension.Crossfade";
DWORD scale(DWORD pixel, unsigned weight) {
    // Scales all four premultiplied channels by weight/256.
    const DWORD rb = ((pixel & 0x00ff00ff) * weight >> 8) & 0x00ff00ff;
    const DWORD ag = ((pixel >> 8 & 0x00ff00ff) * weight) & 0xff00ff00;
    return rb | ag;
}
}

Crossfade::~Crossfade() { reset(); }

void Crossfade::releaseBitmap() {
    if (dc_ && previous_) SelectObject(dc_, previous_);
    if (bitmap_) DeleteObject(bitmap_);
    if (dc_) DeleteDC(dc_);
    dc_ = nullptr; bitmap_ = nullptr; previous_ = nullptr; pixels_ = nullptr;
    width_ = height_ = 0;
}

void Crossfade::reset() {
    if (window_ && IsWindow(window_)) DestroyWindow(window_);
    window_ = owner_ = nullptr;
    releaseBitmap();
    opacity_ = 1;
}

bool Crossfade::capture(HWND window, int radius) {
    RECT bounds{};
    if (!window || !IsWindowVisible(window) || !GetWindowRect(window, &bounds)) return false;
    const int w = width(bounds), h = height(bounds);
    if (w <= 0 || h <= 0 || static_cast<unsigned long long>(w) * h > 8'000'000) return false;

    // Keep the image still on screen, if any, to blend it over the new copy.
    std::vector<DWORD> earlier;
    double earlierOpacity = 0;
    if (pixels_ && window == owner_ && w == width_ && h == height_) {
        earlier.assign(pixels_, pixels_ + static_cast<size_t>(w) * h);
        earlierOpacity = opacity_;
    }
    if (window != owner_) reset();
    else releaseBitmap();

    const auto source = GetDCEx(window, nullptr, DCX_WINDOW | DCX_CACHE);
    if (!source) return false;
    dc_ = CreateCompatibleDC(source);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
    if (dc_) bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels_), nullptr, 0);
    if (bitmap_) previous_ = SelectObject(dc_, bitmap_);
    const bool copied = previous_ && previous_ != HGDI_ERROR && BitBlt(dc_, 0, 0, w, h, source, 0, 0, SRCCOPY);
    ReleaseDC(window, source);
    if (!copied) { if (previous_ == HGDI_ERROR) previous_ = nullptr; releaseBitmap(); return false; }
    GdiFlush();
    width_ = w; height_ = h; owner_ = window;

    const SurfaceShape shape{w, h, radius};
    const int corner = std::clamp(radius, 0, std::min(w, h) / 2);
    const unsigned keep = static_cast<unsigned>(earlierOpacity * 256 + .5);
    for (int y = 0; y < h; ++y) {
        auto* row = pixels_ + static_cast<size_t>(y) * w;
        // The same rows as SurfaceShape::region(), which clips the window: only corner rows are narrower.
        int left = 0;
        if (y < corner || y >= h - corner) while (left < corner && !shape.contains(left, y)) ++left;
        const int right = w - left;
        for (int x = 0; x < w; ++x) {
            if (x < left || x >= right) { row[x] = 0; continue; }
            DWORD pixel = row[x] | 0xff000000;
            const DWORD before = keep ? earlier[static_cast<size_t>(y) * w + x] : 0;
            // What was removed from the earlier image has nothing to blend with.
            if (before >> 24) pixel = scale(before, keep) + scale(pixel, 256 - keep);
            row[x] = pixel;
        }
    }
    opacity_ = 1;
    return true;
}

void Crossfade::limit(const RECT& area) {
    if (!pixels_) return;
    for (int y = 0; y < height_; ++y)
        for (int x = 0; x < width_; ++x)
            if (x < area.left || x >= area.right || y < area.top || y >= area.bottom)
                pixels_[static_cast<size_t>(y) * width_ + x] = 0;
}

bool Crossfade::show(double opacity) {
    if (!pixels_ || !owner_ || !IsWindow(owner_)) return false;
    if (!window_) {
        WNDCLASSW type{};
        type.hInstance = instance(); type.lpszClassName = imageClass; type.lpfnWndProc = DefWindowProcW;
        if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        // Owned by the window, so it stays just above it. Clicks pass through to the window.
        window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            imageClass, L"", WS_POPUP, 0, 0, 0, 0, owner_, nullptr, instance(), nullptr);
        if (!window_) return false;
    }
    RECT bounds{};
    GetWindowRect(owner_, &bounds);
    opacity_ = std::clamp(opacity, 0.0, 1.0);
    POINT position{bounds.left, bounds.top}, origin{};
    SIZE extent{width_, height_};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(opacity_ * 255 + .5), AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(window_, nullptr, &position, &extent, dc_, &origin, 0, &blend, ULW_ALPHA)) return false;
    if (!IsWindowVisible(window_)) ShowWindow(window_, SW_SHOWNOACTIVATE);
    return true;
}

}
