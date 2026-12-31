#include "graphics/icon_images.h"
#include <commoncontrols.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <utility>

namespace dx {
namespace {
// The shell keeps every icon of 256 pixels that a process has asked for in a list of that process, 256 KB each,
// and lets none of them go: with the Dock and the first page of the launcher that came to 10 to 18 MB. What has
// been read is taken out again; asked for once more, the shell loads it anew.
// Icons are read by several threads at once. One that is read while another is taken out can come out as the
// picture of another app, so taking out waits until nobody reads.
class ShellIconList {
public:
    [[nodiscard]] std::shared_lock<std::shared_timed_mutex> read() { return std::shared_lock(gate_); }
    void spent(int index) {
        bool wait=false;
        {
            std::lock_guard lock(mutex_);
            spent_.push_back(index);
            wait=spent_.size()>=waitAt_;
        }
        // Mostly somebody else still reads, and whoever reads last takes out what the others have left. Nobody
        // can start to read during a wait, so that is only done for several icons at once. An answer of the
        // shell that does not come, for a drive that is gone, ends the wait, and the next one comes twice as late.
        std::unique_lock alone(gate_,std::try_to_lock);
        if(!alone&&(!wait||!alone.try_lock_for(std::chrono::milliseconds(50)))){
            if(wait){
                std::lock_guard lock(mutex_);
                waitAt_=std::max(waitFirst,spent_.size()*2); // Another thread may have emptied it just now.
            }
            return;
        }
        std::vector<int> indices;
        {
            std::lock_guard lock(mutex_);
            indices=std::exchange(spent_,{});
            waitAt_=waitFirst;
        }
        ComPtr<IImageList2> list;
        const bool there=SUCCEEDED(SHGetImageList(SHIL_JUMBO,IID_PPV_ARGS(&list)));
        for(const int at:indices)if(!there||FAILED(list->DiscardImages(at,at,ILDI_PURGE)))++failures; // It grows, as it did before.
    }
    std::atomic<unsigned> failures{};
private:
    static constexpr size_t waitFirst=4; // A megabyte.
    std::shared_timed_mutex gate_;
    std::mutex mutex_;
    std::vector<int> spent_;
    size_t waitAt_{waitFirst};
};
// Never destroyed: a loader that waits for the shell can outlive everything else at exit.
ShellIconList& shellIcons() {
    static auto& list=*new ShellIconList;
    return list;
}
}
DockImages::Image DockImages::decode(HICON icon,int side) {
    if(!icon)return {};
    if(!factory_&&FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory_))))return {};
    ComPtr<IWICBitmap> bitmap;
    if(FAILED(factory_->CreateBitmapFromHICON(icon,&bitmap)))return {};
    return decode(bitmap.Get(),side);
}
DockImages::Image DockImages::decode(IWICBitmapSource* source,int most) {
    most=std::clamp(most,16,256);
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
    const int longest=std::max(width(visible),height(visible));
    const int side=std::min(longest,most);
    const int outWidth=std::max(1,MulDiv(width(visible),side,longest));
    const int outHeight=std::max(1,MulDiv(height(visible),side,longest));
    const UINT stride=outWidth*4,size=stride*outHeight;
    auto result=std::make_unique<BYTE[]>(size);
    if(longest<=most){
        for(int y=0;y<outHeight;++y)std::memcpy(result.get()+y*stride,
            bytes.data()+(static_cast<size_t>(visible.top+y)*w+visible.left)*4,stride);
    }else{
        ComPtr<IWICBitmapClipper> clip;
        ComPtr<IWICBitmapScaler> scale;
        const WICRect bounds{visible.left,visible.top,width(visible),height(visible)};
        if(FAILED(factory_->CreateBitmapClipper(&clip))||FAILED(clip->Initialize(converter.Get(),&bounds))||
            FAILED(factory_->CreateBitmapScaler(&scale))||
            FAILED(scale->Initialize(clip.Get(),outWidth,outHeight,WICBitmapInterpolationModeFant))||
            FAILED(scale->CopyPixels(nullptr,stride,size,result.get())))return {};
    }
    return {std::move(result),{0,0,outWidth,outHeight},0};
}
unsigned DockImages::listFailures() { return shellIcons().failures; }
DockImages::Image DockImages::extractFromFile(const std::wstring& target,int side) {
    if(target.empty()||target.starts_with(L"shell:")||target.starts_with(L"::"))return {};
    side=std::clamp(side,16,256);
    HICON icon{};
    UINT iconId{};
    if(PrivateExtractIconsW(target.c_str(),0,side,side,&icon,&iconId,1,0)!=1||!icon)return {};
    auto image=decode(icon,side);
    DestroyIcon(icon);
    return image;
}
DockImages::Image DockImages::loadFresh(const std::wstring& target,int side) {
    side=std::clamp(side,16,256);
    if(!target.starts_with(L"shell:")&&!target.starts_with(L"::")){
        if(auto image=extractFromFile(target,side);image.pixels)return image;
    }
    return load(target,side);
}
DockImages::Image DockImages::load(const std::wstring& target,int side) {
    int index=-1;
    Image image;
    {
        const auto reading=shellIcons().read();
        image=read(target,std::clamp(side,16,256),index);
    }
    if(index>=0)shellIcons().spent(index);
    return image;
}
// index: of the icon in the lists of the shell, where it has one.
DockImages::Image DockImages::read(const std::wstring& target,int side,int& index) {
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
        index=details.iIcon;
        for(const int size:{SHIL_JUMBO,SHIL_EXTRALARGE,SHIL_LARGE}){
            ComPtr<IImageList> list;
            if(FAILED(SHGetImageList(size,IID_PPV_ARGS(&list))))continue;
            HICON icon{};
            if(FAILED(list->GetIcon(details.iIcon,ILD_TRANSPARENT,&icon)))continue;
            consider(decode(icon,side));
            DestroyIcon(icon);
            if(std::max(width(best.visible),height(best.visible))>=side)return best;
        }
    }
    if(!best.pixels&&!target.starts_with(L"shell:")&&!target.starts_with(L"::")){
        consider(extractFromFile(target,side));
        if(!best.pixels&&!shellImage)SHCreateItemFromParsingName(target.c_str(),nullptr,IID_PPV_ARGS(&shellImage));
    }
    if(shellImage){
        HBITMAP icon{};
        if(SUCCEEDED(shellImage->GetImage({side,side},SIIGBF_ICONONLY|SIIGBF_BIGGERSIZEOK,&icon))&&icon){
            if(factory_||SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory_)))){
                ComPtr<IWICBitmap> bitmap;
                if(SUCCEEDED(factory_->CreateBitmapFromHBITMAP(icon,nullptr,WICBitmapUsePremultipliedAlpha,&bitmap)))
                    consider(decode(bitmap.Get(),side));
            }
            DeleteObject(icon);
        }
    }
    return best;
}
// Every pixel of the result is the mean of the part of the picture that it covers. The colours are already
// multiplied by their alpha, so the mean of the four channels is the right one.
DockImages::Image DockImages::reduced(const Image& image,int side) {
    const int w=width(image.visible),h=height(image.visible),longest=std::max(w,h);
    if(!image.pixels||side<1||w<1||h<1||longest<=side)return {};
    const int outWidth=std::max(1,MulDiv(w,side,longest)),outHeight=std::max(1,MulDiv(h,side,longest));
    // First every row at the new width, then the rows together.
    std::vector<float> rows(static_cast<size_t>(outWidth)*h*4);
    const auto shrink=[](const auto& from,auto&& to,int length,int outLength){
        const double step=static_cast<double>(length)/outLength;
        for(int out=0;out<outLength;++out){
            const double start=out*step,end=std::min<double>(length,start+step);
            float sum[4]{};
            for(int at=static_cast<int>(start);at<length&&at<end;++at){
                const float part=static_cast<float>(std::min<double>(at+1,end)-std::max<double>(at,start));
                for(int channel=0;channel<4;++channel)sum[channel]+=part*from(at,channel);
            }
            for(int channel=0;channel<4;++channel)to(out,channel,sum[channel]/static_cast<float>(end-start));
        }
    };
    for(int y=0;y<h;++y){
        const BYTE* line=image.pixels.get()+static_cast<size_t>(y)*w*4;
        float* target=rows.data()+static_cast<size_t>(y)*outWidth*4;
        shrink([&](int x,int channel){return static_cast<float>(line[x*4+channel]);},
            [&](int x,int channel,float value){target[x*4+channel]=value;},w,outWidth);
    }
    auto result=std::make_unique<BYTE[]>(static_cast<size_t>(outWidth)*outHeight*4);
    for(int x=0;x<outWidth;++x)
        shrink([&](int y,int channel){return rows[(static_cast<size_t>(y)*outWidth+x)*4+channel];},
            [&](int y,int channel,float value){
                result[(static_cast<size_t>(y)*outWidth+x)*4+channel]=static_cast<BYTE>(std::clamp(std::lround(value),0L,255L));
            },h,outHeight);
    return {std::move(result),{0,0,outWidth,outHeight},0};
}
bool DockImages::draw(HDC dc,RECT area,const Image& image) {
    if(!image.pixels||IsRectEmpty(&area))return false;
    const auto& a=image.visible;
    const float scale=std::min(width(area)/static_cast<float>(width(a)),height(area)/static_cast<float>(height(a)));
    const int w=std::max(1,static_cast<int>(std::lround(width(a)*scale))),h=std::max(1,static_cast<int>(std::lround(height(a)*scale)));
    const Gdiplus::Rect targetBounds(area.left+(width(area)-w)/2,area.top+(height(area)-h)/2,w,h);
    Gdiplus::Bitmap bitmap(width(a),height(a),width(a)*4,PixelFormat32bppPARGB,image.pixels.get());
    if(bitmap.GetLastStatus()!=Gdiplus::Ok)return false;
    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    Gdiplus::ImageAttributes edges;
    edges.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    return graphics.DrawImage(&bitmap,targetBounds,a.left,a.top,width(a),height(a),Gdiplus::UnitPixel,&edges)==Gdiplus::Ok;
}
}
