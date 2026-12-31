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
    // The longest side of an image that is kept. Icons are drawn at 54 DIP at most outside the launcher that
    // covers the screen, and the launcher keeps up to 192 of them, so a 256 pixel icon is scaled down once
    // instead of being held at full size.
    static constexpr int keptSide=128;
    // side: the longest side to give, up to 256. More than keptSide is for a picture that is drawn that large
    // and not kept (app/tool/launcher_icons.h): 192 icons of 256 pixels would be 50 MB.
    Image load(const std::wstring& target,int side=keptSide);
    Image loadFresh(const std::wstring& target,int side=keptSide);
    static bool draw(HDC dc,RECT area,const Image& image);
    // The same picture with `side` pixels at its longest, for whoever keeps it and draws it no larger. Without
    // pixels where the image is already that small: the caller then keeps what it has.
    static Image reduced(const Image& image,int side);
    // How many times the shell would not let go of an icon that was read (icon_images.cpp). Its list grows then.
    static unsigned listFailures();
    static size_t bytes(const Image& image) {
        return image.pixels?static_cast<size_t>(width(image.visible))*height(image.visible)*4:0;
    }
private:
    ComPtr<IWICImagingFactory> factory_;
    Image decode(IWICBitmapSource* source,int side);
    Image extractFromFile(const std::wstring& target,int side);
    Image read(const std::wstring& target,int side,int& index);
public:
    Image decode(HICON icon,int side=keptSide);
};
}
