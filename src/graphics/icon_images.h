#pragma once
#include "core/common.h"
#include <gdiplus.h>
#include <wincodec.h>
#include <unordered_map>

namespace dx {
class DockImages {
public:
    struct Image {
        std::unique_ptr<Gdiplus::Bitmap> pixels;
        RECT visible{};
        unsigned long long used{};
    };
    Image load(const std::wstring& target);
    static bool draw(HDC dc,RECT area,const Image& image);
private:
    ComPtr<IWICImagingFactory> factory_;
    std::unordered_map<std::wstring,Image> images_;
    unsigned long long use_{};
    Image decode(IWICBitmapSource* source);
public:
    Image decode(HICON icon);
    bool draw(HDC dc,RECT area,const std::wstring& target);
    void clear(){images_.clear();factory_.Reset();}
};
}
