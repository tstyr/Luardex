#pragma once
#include "core/common.h"
#include <gdiplus.h>
#include <wincodec.h>

namespace dx {
class DockImages {
public:
    struct Image {
        // Top-down PBGRA. A slow shell call can outlive the UI's GDI+ session.
        std::unique_ptr<BYTE[]> pixels;
        RECT visible{};
        unsigned long long used{};
    };
    Image load(const std::wstring& target);
    static bool draw(HDC dc,RECT area,const Image& image);
private:
    ComPtr<IWICImagingFactory> factory_;
    Image decode(IWICBitmapSource* source);
public:
    Image decode(HICON icon);
};
}
