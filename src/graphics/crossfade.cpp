#include "graphics/crossfade.h"
#include "graphics/glass.h"
#include <new>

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

void Crossfade::reset() {
    if (window_ && IsWindow(window_)) DestroyWindow(window_);
    window_ = owner_ = nullptr;
    image_.reset();
    width_ = height_ = 0;
    opacity_ = 1;
}

bool Crossfade::capture(HWND window, int radius) {
    RECT bounds{};
    if (!window || !IsWindowVisible(window) || !GetWindowRect(window, &bounds)) return false;
    const int w = width(bounds), h = height(bounds);
    if (w <= 0 || h <= 0 || static_cast<unsigned long long>(w) * h > surfacePixelLimit) return false;

    // Keep the previous DIB itself until blending finishes. A second change during a fade
    // needs neither a full-frame heap copy nor a read back from the layered window.
    if (window != owner_) reset();
    if (w != width_ || h != height_ || opacity_ == 0) image_.reset();

    const auto source = GetDCEx(window, nullptr, DCX_WINDOW | DCX_CACHE);
    if (!source) { reset(); return false; }
    std::unique_ptr<DibCanvas> next(new (std::nothrow) DibCanvas(w, h, source));
    const bool copied = next && *next && BitBlt(next->dc, 0, 0, w, h, source, 0, 0, SRCCOPY);
    ReleaseDC(window, source);
    if (!copied || !GdiFlush()) { reset(); return false; }

    const SurfaceShape shape{w, h, radius};
    const int corner = std::clamp(radius, 0, std::min(w, h) / 2);
    const unsigned keep = image_ ? static_cast<unsigned>(opacity_ * 256 + .5) : 0;
    for (int y = 0; y < h; ++y) {
        const auto offset = static_cast<size_t>(y) * w;
        auto* row = next->pixels + offset;
        // The same rows as SurfaceShape::region(), which clips the window: only corner rows are narrower.
        int left = 0;
        if (y < corner || y >= h - corner) while (left < corner && !shape.contains(left, y)) ++left;
        const int right = w - left;
        std::fill_n(row, left, 0u);
        std::fill(row + right, row + w, 0u);
        if (!keep) {
            for (int x = left; x < right; ++x) row[x] |= 0xff000000;
            continue;
        }
        const auto* earlier = image_->pixels + offset;
        for (int x = left; x < right; ++x) {
            DWORD pixel = row[x] | 0xff000000;
            const DWORD before = earlier[x];
            // What was removed from the earlier image has nothing to blend with.
            if (before >> 24) pixel = scale(before, keep) + scale(pixel, 256 - keep);
            row[x] = pixel;
        }
    }
    image_ = std::move(next);
    width_ = w; height_ = h; owner_ = window;
    opacity_ = 1;
    return true;
}

void Crossfade::limit(const RECT& area) {
    if (!image_) return;
    const RECT bounds{0, 0, width_, height_};
    RECT kept{};
    IntersectRect(&kept, &bounds, &area);
    for (int y = 0; y < height_; ++y) {
        auto* row = image_->pixels + static_cast<size_t>(y) * width_;
        if (y < kept.top || y >= kept.bottom) std::fill_n(row, width_, 0u);
        else {
            std::fill_n(row, kept.left, 0u);
            std::fill(row + kept.right, row + width_, 0u);
        }
    }
}

bool Crossfade::show(double opacity) {
    if (!image_ || !owner_ || !IsWindow(owner_)) return false;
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
    if (!GetWindowRect(owner_, &bounds)) return false;
    opacity_ = std::clamp(opacity, 0.0, 1.0);
    POINT position{bounds.left, bounds.top}, origin{};
    SIZE extent{width_, height_};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(opacity_ * 255 + .5), AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(window_, nullptr, &position, &extent, image_->dc, &origin, 0, &blend, ULW_ALPHA)) return false;
    if (!IsWindowVisible(window_)) ShowWindow(window_, SW_SHOWNOACTIVATE);
    return true;
}

}
