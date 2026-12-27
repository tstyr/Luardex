#pragma once
#include <windows.h>

namespace dx::ui {
// A top-down 32-bit DIB and the memory DC that selects it. Keep the two together
// so that even an early return from a painter releases them in the right order.
class DibCanvas {
public:
    DibCanvas(int width, int height, HDC compatible = nullptr) {
        if (width <= 0 || height <= 0) return;
        dc = CreateCompatibleDC(compatible);
        if (!dc) return;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
        void* data{};
        bitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        if (!bitmap_ || !data) return;
        const auto previous = SelectObject(dc, bitmap_);
        if (!previous || previous == HGDI_ERROR) return;
        previous_ = previous;
        pixels = static_cast<DWORD*>(data);
    }
    DibCanvas(const DibCanvas&) = delete;
    DibCanvas& operator=(const DibCanvas&) = delete;
    ~DibCanvas() {
        if (previous_) SelectObject(dc, previous_);
        if (bitmap_) DeleteObject(bitmap_);
        if (dc) DeleteDC(dc);
    }
    explicit operator bool() const { return pixels != nullptr; }
    HDC dc{};
    DWORD* pixels{};

private:
    HBITMAP bitmap_{};
    HGDIOBJ previous_{};
};
}
