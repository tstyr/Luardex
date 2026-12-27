#include "graphics/thumbnails.h"
#include "core/background.h"
#include "core/worker_apartment.h"
#include <shobjidl.h>
#include <wincodec.h>
#include <cmath>
#include <deque>
#include <mutex>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <winrt/base.h>

namespace dx {
namespace {
constexpr size_t cacheBytes=4*1024*1024;
constexpr ULONGLONG inSightMs=1000; // What was drawn within this time stays, or the pictures in sight would push each other out.
constexpr int widePart=166; // Percent of a tile.
constexpr wchar_t wideMark=L'*'; // No path holds this character.
std::wstring keyOf(const std::wstring& path,bool wide) {return wide?wideMark+path:path;}
size_t bytesOf(SIZE size) {return static_cast<size_t>(size.cx)*size.cy*4;}

HBITMAP canvas(int w,int h,DWORD** bits) {
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* data{};
    const auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&data,nullptr,0);
    if(bits)*bits=static_cast<DWORD*>(data);
    return bitmap;
}
// Fills area with the middle of the bitmap.
bool cover(HDC dc,RECT area,HBITMAP bitmap) {
    BITMAP data{};
    if(!GetObjectW(bitmap,sizeof(data),&data)||!data.bmWidth||!data.bmHeight)return false;
    const auto source=CreateCompatibleDC(dc);
    if(!source)return false;
    const auto old=SelectObject(source,bitmap);
    if(data.bmWidth==width(area)&&data.bmHeight==height(area)){
        const bool copied=BitBlt(dc,area.left,area.top,data.bmWidth,data.bmHeight,source,0,0,SRCCOPY)!=FALSE;
        SelectObject(source,old);DeleteDC(source);
        return copied;
    }
    const double targetAspect=static_cast<double>(width(area))/std::max(1,static_cast<int>(height(area)));
    const double sourceAspect=static_cast<double>(data.bmWidth)/data.bmHeight;
    const int drawW=sourceAspect>targetAspect?static_cast<int>(data.bmHeight*targetAspect):data.bmWidth;
    const int drawH=sourceAspect<targetAspect?static_cast<int>(data.bmWidth/targetAspect):data.bmHeight;
    const auto mode=SetStretchBltMode(dc,HALFTONE);
    const bool ok=StretchBlt(dc,area.left,area.top,width(area),height(area),source,
        (data.bmWidth-drawW)/2,(data.bmHeight-drawH)/2,drawW,drawH,SRCCOPY)!=0;
    SetStretchBltMode(dc,mode);SelectObject(source,old);DeleteDC(source);
    return ok;
}
// The shell hands out bitmaps of any size; what is kept has the size that is drawn.
HBITMAP fitted(HBITMAP picture,SIZE size) {
    const auto dc=CreateCompatibleDC(nullptr);
    const auto bitmap=dc?canvas(size.cx,size.cy,nullptr):nullptr;
    bool ok=false;
    if(bitmap){
        const auto old=SelectObject(dc,bitmap);
        ok=cover(dc,{0,0,size.cx,size.cy},picture);
        GdiFlush();SelectObject(dc,old);
    }
    if(dc)DeleteDC(dc);
    if(!ok&&bitmap)DeleteObject(bitmap);
    return ok?bitmap:nullptr;
}
// Explorer can be set to show icons only, and then the shell has no picture for anyone. Pictures are read here then.
HBITMAP decoded(const std::wstring& file,SIZE size) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))||
        FAILED(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder))||
        FAILED(decoder->GetFrame(0,&frame)))return nullptr;
    WICBitmapTransformOptions turn=WICBitmapTransformRotate0; // Cameras note how they were held.
    if(ComPtr<IWICMetadataQueryReader> notes;SUCCEEDED(frame->GetMetadataQueryReader(&notes))){
        PROPVARIANT value{};
        if(SUCCEEDED(notes->GetMetadataByName(L"System.Photo.Orientation",&value))&&value.vt==VT_UI2)
            turn=value.uiVal==3?WICBitmapTransformRotate180:value.uiVal==6?WICBitmapTransformRotate90:
                value.uiVal==8?WICBitmapTransformRotate270:WICBitmapTransformRotate0;
        PropVariantClear(&value);
    }
    if(turn==WICBitmapTransformRotate90||turn==WICBitmapTransformRotate270)std::swap(size.cx,size.cy);
    UINT w{},h{};
    if(FAILED(frame->GetSize(&w,&h))||!w||!h)return nullptr;
    const double scale=std::max(static_cast<double>(size.cx)/w,static_cast<double>(size.cy)/h);
    const UINT fullW=std::max<UINT>(size.cx,static_cast<UINT>(std::lround(w*scale))),fullH=std::max<UINT>(size.cy,static_cast<UINT>(std::lround(h*scale)));
    const WICRect middle{static_cast<INT>(fullW-size.cx)/2,static_cast<INT>(fullH-size.cy)/2,size.cx,size.cy};
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapClipper> clipper;
    ComPtr<IWICFormatConverter> converter;
    ComPtr<IWICBitmap> still;
    ComPtr<IWICBitmapFlipRotator> rotator;
    if(FAILED(factory->CreateBitmapScaler(&scaler))||FAILED(scaler->Initialize(frame.Get(),fullW,fullH,WICBitmapInterpolationModeFant))||
        FAILED(factory->CreateBitmapClipper(&clipper))||FAILED(clipper->Initialize(scaler.Get(),&middle))||
        FAILED(factory->CreateFormatConverter(&converter))||FAILED(converter->Initialize(clipper.Get(),GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))||
        FAILED(factory->CreateBitmapFromSource(converter.Get(),WICBitmapCacheOnLoad,&still))||
        FAILED(factory->CreateBitmapFlipRotator(&rotator))||FAILED(rotator->Initialize(still.Get(),turn))||
        FAILED(rotator->GetSize(&w,&h)))return nullptr;
    DWORD* bits{};
    const auto bitmap=canvas(static_cast<int>(w),static_cast<int>(h),&bits);
    if(!bitmap)return nullptr;
    if(SUCCEEDED(rotator->CopyPixels(nullptr,w*4,w*h*4,reinterpret_cast<BYTE*>(bits))))return bitmap;
    DeleteObject(bitmap);
    return nullptr;
}
bool gone(const std::wstring& file) {
    if(GetFileAttributesW(file.c_str())!=INVALID_FILE_ATTRIBUTES)return false;
    switch(GetLastError()){
    case ERROR_FILE_NOT_FOUND:case ERROR_PATH_NOT_FOUND:case ERROR_INVALID_DRIVE:case ERROR_NOT_READY:
    case ERROR_BAD_NETPATH:case ERROR_BAD_NET_NAME:case ERROR_NETWORK_UNREACHABLE:case ERROR_DEV_NOT_EXIST:return true;
    default:return false; // It may be there and only be out of reach.
    }
}
}
struct Thumbnails::State {
    struct DeletePicture {
        void operator()(HBITMAP bitmap) const noexcept {DeleteObject(bitmap);}
    };
    using Picture=std::unique_ptr<std::remove_pointer_t<HBITMAP>,DeletePicture>;
    struct Entry { Picture bitmap; bool missing{}; size_t bytes{}; ULONGLONG used{}; };
    using Cache=std::unordered_map<std::wstring,Entry>;
    void clear() {
        ++era;
        pending.clear();requested.clear();
        cache.clear();held=0;
    }
    void drop(Cache::iterator at) {
        held-=at->second.bytes;
        cache.erase(at);
    }
    void keep(const std::wstring& key,Entry entry) {
        if(key.front()==wideMark)for(auto at=cache.begin();at!=cache.end();){
            const auto old=at++;
            if(old->first.front()==wideMark)drop(old);
        }
        const auto now=GetTickCount64();
        while(!cache.empty()&&(held+entry.bytes>cacheBytes||cache.size()>=256)){
            const auto oldest=std::min_element(cache.begin(),cache.end(),[](const auto& a,const auto& b){return a.second.used<b.second.used;});
            if(oldest->second.used+inSightMs>now)break;
            drop(oldest);
        }
        entry.used=now;
        const auto [at,inserted]=cache.try_emplace(key,std::move(entry));
        if(inserted)held+=at->second.bytes;
    }
    std::mutex mutex;
    HWND owner{};
    std::deque<std::wstring> pending;
    std::unordered_set<std::wstring> requested;
    Cache cache;
    size_t held{};
    unsigned long long era{};
    SIZE tile{189,106};
    bool running{},notificationPending{};
    void notify() {
        // One message covers all results committed before the UI acknowledges it.
        if(owner&&!notificationPending)notificationPending=PostMessageW(owner,WM_THUMBNAILS,0,0)!=FALSE;
    }
    // The pictures that were asked for are asked for again when they are drawn next.
    void failed(){std::lock_guard lock(mutex);pending.clear();requested.clear();running=false;}
};
Thumbnails::Thumbnails(HWND owner):state_(std::make_shared<State>()){state_->owner=owner;}
Thumbnails::~Thumbnails(){std::lock_guard lock(state_->mutex);state_->owner=nullptr;}
void Thumbnails::request(const std::wstring& path,bool wide){
    if(path.empty())return;
    {
        const auto key=keyOf(path,wide);
        std::lock_guard lock(state_->mutex);
        if(state_->cache.contains(key)||state_->requested.contains(key)||state_->pending.size()>=40)return;
        if(wide)state_->pending.push_front(key);else state_->pending.push_back(key);
        state_->requested.insert(key);
        if(state_->running)return;
        state_->running=true;
    }
    if(!runInBackground(L"thumbnails",[state=state_]{
        try{
            const WorkerApartment apartment;
            for(;;){
                std::wstring key;
                unsigned long long era{};
                SIZE size{};
                {
                    std::lock_guard lock(state->mutex);
                    if(!state->owner||state->pending.empty()){state->running=false;break;}
                    key=std::move(state->pending.front());state->pending.pop_front();era=state->era;size=state->tile;
                }
                const bool wide=key.front()==wideMark;
                const auto file=wide?key.substr(1):key;
                if(wide)size={size.cx*widePart/100,size.cy*widePart/100};
                ComPtr<IShellItemImageFactory> factory;
                State::Entry entry;
                HBITMAP bitmap{};
                if(SUCCEEDED(SHCreateItemFromParsingName(file.c_str(),nullptr,IID_PPV_ARGS(&factory))))
                    factory->GetImage(size,SIIGBF_THUMBNAILONLY|SIIGBF_BIGGERSIZEOK,&bitmap);
                const State::Picture source(bitmap);
                entry.bitmap.reset(source?fitted(source.get(),size):decoded(file,size));
                if(entry.bitmap)entry.bytes=bytesOf(size);
                else entry.missing=gone(file);
                std::lock_guard lock(state->mutex);
                if(era!=state->era)continue; // Released meanwhile.
                state->requested.erase(key);
                state->keep(key,std::move(entry));
                state->notify();
            }
        }catch(...){state->failed();}
    }))state_->failed();
}
Thumbnails::Look Thumbnails::look(const std::wstring& path,bool wide) const {
    std::lock_guard lock(state_->mutex);
    const auto found=state_->cache.find(keyOf(path,wide));
    if(found==state_->cache.end())return Look::waiting;
    return found->second.bitmap?Look::ready:found->second.missing?Look::missing:Look::none;
}
bool Thumbnails::draw(HDC dc,RECT area,const std::wstring& path,bool wide){
    std::lock_guard lock(state_->mutex);
    const auto found=state_->cache.find(keyOf(path,wide));
    if(found==state_->cache.end()||!found->second.bitmap)return false;
    found->second.used=GetTickCount64();
    return cover(dc,area,found->second.bitmap.get());
}
bool Thumbnails::drawRound(HDC dc,RECT area,const std::wstring& path,int radius,BYTE shade,bool wide) {
    const int w=static_cast<int>(width(area)),h=static_cast<int>(height(area));
    if(w<=0||h<=0)return false;
    DWORD* bits{};
    const auto memory=CreateCompatibleDC(dc);
    const auto bitmap=memory?canvas(w,h,&bits):nullptr;
    bool ok=false;
    if(bitmap){
        const auto old=SelectObject(memory,bitmap);
        if(draw(memory,{0,0,w,h},path,wide)){
            GdiFlush();
            radius=std::clamp(radius,0,std::min(w,h)/2);
            for(int y=0;y<h;++y){
                auto* row=bits+static_cast<size_t>(y)*w;
                const bool edge=y<radius||y>=h-radius;
                for(int x=0;x<w;++x){
                    unsigned alpha=255;
                    if(edge&&(x<radius||x>=w-radius)){
                        const double dx=x<radius?radius-x-.5:x+.5-(w-radius),dy=y<radius?radius-y-.5:y+.5-(h-radius);
                        alpha=static_cast<unsigned>(std::lround(255*std::clamp(radius-std::hypot(dx,dy)+.5,0.0,1.0)));
                    }
                    const auto part=[&](int shift){return ((row[x]>>shift&255)*alpha/255*(255u-shade)/255)<<shift;};
                    row[x]=alpha<<24|part(16)|part(8)|part(0);
                }
            }
            ok=AlphaBlend(dc,area.left,area.top,w,h,memory,0,0,w,h,{AC_SRC_OVER,0,255,AC_SRC_ALPHA})!=FALSE;
        }
        SelectObject(memory,old);DeleteObject(bitmap);
    }
    if(memory)DeleteDC(memory);
    return ok;
}
void Thumbnails::setTile(SIZE size) {
    std::lock_guard lock(state_->mutex);
    if(size.cx<=0||size.cy<=0||(size.cx==state_->tile.cx&&size.cy==state_->tile.cy))return;
    state_->tile=size;
    state_->clear();
}
void Thumbnails::acknowledge() {
    std::lock_guard lock(state_->mutex);
    state_->notificationPending=false;
}
void Thumbnails::retry() {
    std::lock_guard lock(state_->mutex);
    for(auto at=state_->cache.begin();at!=state_->cache.end();){
        const auto old=at++;
        if(!old->second.bitmap)state_->drop(old);
    }
}
void Thumbnails::release() {
    std::lock_guard lock(state_->mutex);
    state_->clear();
}
COLORREF Thumbnails::tint(const std::wstring& path) {
    if (path.empty()) return CLR_INVALID;
    constexpr int side = 15;
    auto dc = CreateCompatibleDC(nullptr);
    if (!dc) return CLR_INVALID;
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=side;info.bmiHeader.biHeight=-side;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits{};
    const auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap||!bits){if(bitmap)DeleteObject(bitmap);DeleteDC(dc);return CLR_INVALID;}
    auto selected=SelectObject(dc,bitmap);
    COLORREF color=CLR_INVALID;
    if(draw(dc,{0,0,side,side},path)){
        GdiFlush();
        const auto pixels=static_cast<const DWORD*>(bits);
        unsigned r=0,g=0,b=0,weight=0;
        for(int i=0;i<side*side;++i){
            const auto red=(pixels[i]>>16)&255,green=(pixels[i]>>8)&255,blue=pixels[i]&255;
            const auto saturation=std::max({red,green,blue})-std::min({red,green,blue});
            const auto vote=5+saturation/12;
            r+=red*vote;g+=green*vote;b+=blue*vote;weight+=vote;
        }
        if(weight)color=RGB(r/weight,g/weight,b/weight);
    }
    SelectObject(dc,selected);DeleteObject(bitmap);DeleteDC(dc);
    if(color==CLR_INVALID)request(path);
    return color;
}
}
