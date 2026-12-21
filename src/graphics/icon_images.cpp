#include "graphics/icon_images.h"
#include <commoncontrols.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <cstring>

namespace dx {
namespace {
// Icons are drawn at 54 DIP at most, and the launcher keeps up to 192 of them, so a 256 pixel icon
// is scaled down once instead of being held at full size.
constexpr int keptSide=128;
DockImages::Image kept(DockImages::Image image) {
    if(!image.pixels)return image;
    const auto from=image.visible;
    const int longest=std::max(width(from),height(from));
    if(longest<=keptSide)return image;
    const int w=std::max(1,MulDiv(width(from),keptSide,longest)),h=std::max(1,MulDiv(height(from),keptSide,longest));
    auto result=std::make_unique<Gdiplus::Bitmap>(w,h,PixelFormat32bppPARGB);
    Gdiplus::Graphics graphics(result.get());
    graphics.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    Gdiplus::ImageAttributes edges;
    edges.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    if(graphics.DrawImage(image.pixels.get(),Gdiplus::Rect(0,0,w,h),from.left,from.top,width(from),height(from),
        Gdiplus::UnitPixel,&edges)!=Gdiplus::Ok)return image;
    return {std::move(result),{0,0,w,h},0};
}
}
DockImages::Image DockImages::decode(HICON icon) {
    if(!icon)return {};
    if(!factory_&&FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory_))))return {};
    ComPtr<IWICBitmap> bitmap;
    if(FAILED(factory_->CreateBitmapFromHICON(icon,&bitmap)))return {};
    return decode(bitmap.Get());
}
DockImages::Image DockImages::decode(IWICBitmapSource* source) {
    ComPtr<IWICFormatConverter> converter;
    if(FAILED(factory_->CreateFormatConverter(&converter))||
        FAILED(converter->Initialize(source,GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return {};
    UINT w{},h{};
    if(FAILED(converter->GetSize(&w,&h))||!w||!h||w>256||h>256)return {};
    std::vector<BYTE> bytes(static_cast<size_t>(w)*h*4);
    if(FAILED(converter->CopyPixels(nullptr,w*4,static_cast<UINT>(bytes.size()),bytes.data())))return {};
    RECT visible{static_cast<LONG>(w),static_cast<LONG>(h),0,0};
    for(LONG y=0;y<static_cast<LONG>(h);++y){
        for(LONG x=0;x<static_cast<LONG>(w);++x){
            if(bytes[(static_cast<size_t>(y)*w+x)*4+3]<16)continue;
            visible.left=std::min(visible.left,x);visible.top=std::min(visible.top,y);
            visible.right=std::max(visible.right,x+1);visible.bottom=std::max(visible.bottom,y+1);
        }
    }
    if(IsRectEmpty(&visible))return {};
    const int visibleWidth=width(visible),visibleHeight=height(visible);
    auto result=std::make_unique<Gdiplus::Bitmap>(visibleWidth,visibleHeight,PixelFormat32bppPARGB);
    Gdiplus::Rect bounds(0,0,visibleWidth,visibleHeight);
    Gdiplus::BitmapData surface{};
    if(result->LockBits(&bounds,Gdiplus::ImageLockModeWrite,PixelFormat32bppPARGB,&surface)!=Gdiplus::Ok)return {};
    for(int y=0;y<visibleHeight;++y)std::memcpy(static_cast<BYTE*>(surface.Scan0)+static_cast<std::ptrdiff_t>(y)*surface.Stride,
        bytes.data()+(static_cast<size_t>(visible.top+y)*w+visible.left)*4,static_cast<size_t>(visibleWidth)*4);
    result->UnlockBits(&surface);
    return {std::move(result),{0,0,visibleWidth,visibleHeight},0};
}
DockImages::Image DockImages::load(const std::wstring& target) {
    SHFILEINFOW details{};
    ComPtr<IShellItemImageFactory> shellImage;
    DWORD_PTR found{};
    if(target.starts_with(L"shell:")||target.starts_with(L"::")){
        PIDLIST_ABSOLUTE item{};
        if(FAILED(SHParseDisplayName(target.c_str(),nullptr,&item,0,nullptr)))return {};
        found=SHGetFileInfoW(reinterpret_cast<LPCWSTR>(item),0,&details,sizeof(details),SHGFI_PIDL|SHGFI_SYSICONINDEX);
        SHCreateItemFromIDList(item,IID_PPV_ARGS(&shellImage));
        CoTaskMemFree(item);
    }else found=SHGetFileInfoW(target.c_str(),0,&details,sizeof(details),SHGFI_SYSICONINDEX);
    Image best{};
    const auto consider=[&](Image candidate){
        if(width(candidate.visible)*height(candidate.visible)>width(best.visible)*height(best.visible))
            best=std::move(candidate);
    };
    if(found){
        for(const int size:{SHIL_JUMBO,SHIL_EXTRALARGE,SHIL_LARGE}){
            ComPtr<IImageList> list;
            if(FAILED(SHGetImageList(size,IID_PPV_ARGS(&list))))continue;
            HICON icon{};
            if(FAILED(list->GetIcon(details.iIcon,ILD_TRANSPARENT,&icon)))continue;
            consider(decode(icon));
            DestroyIcon(icon);
            if(std::max(width(best.visible),height(best.visible))>=keptSide)return kept(std::move(best));
        }
    }
    if(shellImage){
        HBITMAP icon{};
        if(SUCCEEDED(shellImage->GetImage({128,128},SIIGBF_ICONONLY|SIIGBF_BIGGERSIZEOK,&icon))&&icon){
            if(factory_||SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory_)))){
                ComPtr<IWICBitmap> bitmap;
                if(SUCCEEDED(factory_->CreateBitmapFromHBITMAP(icon,nullptr,WICBitmapUsePremultipliedAlpha,&bitmap)))
                    consider(decode(bitmap.Get()));
            }
            DeleteObject(icon);
        }
    }
    return kept(std::move(best));
}
bool DockImages::draw(HDC dc,RECT area,const std::wstring& target) {
    auto found=images_.find(target);
    if(found==images_.end()){
        if(images_.size()>=22){
            const auto oldest=std::min_element(images_.begin(),images_.end(),
                [](const auto& a,const auto& b){return a.second.used<b.second.used;});
            images_.erase(oldest);
        }
        found=images_.emplace(target,load(target)).first;
    }
    auto& image=found->second;
    image.used=++use_;
    return draw(dc,area,image);
}
bool DockImages::draw(HDC dc,RECT area,const Image& image) {
    if(!image.pixels||IsRectEmpty(&area))return false;
    const auto& a=image.visible;
    const float scale=std::min(width(area)/static_cast<float>(width(a)),height(area)/static_cast<float>(height(a)));
    const int w=std::max(1,static_cast<int>(std::lround(width(a)*scale))),h=std::max(1,static_cast<int>(std::lround(height(a)*scale)));
    const Gdiplus::Rect targetBounds(area.left+(width(area)-w)/2,area.top+(height(area)-h)/2,w,h);
    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    Gdiplus::ImageAttributes edges;
    edges.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    return graphics.DrawImage(image.pixels.get(),targetBounds,a.left,a.top,width(a),height(a),Gdiplus::UnitPixel,&edges)==Gdiplus::Ok;
}
}
