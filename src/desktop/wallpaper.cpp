#include "desktop/wallpaper.h"
#include "core/storage.h"
#include "graphics/motion.h"
#include <gdiplus.h>
// Load mfobjects.h through mfapi.h so the SDK restores the original structure packing.
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <shlwapi.h>
#include <wrl/implements.h>

namespace dx {
namespace {
HWND findDesktopHost() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return nullptr;
    DWORD_PTR ignored{};
    SendMessageTimeoutW(progman, 0x052C, 0xD, 1, SMTO_ABORTIFHUNG | SMTO_BLOCK, 350, &ignored);
    DWORD explorer{}; GetWindowThreadProcessId(progman, &explorer);
    auto shellWorker = [explorer](HWND worker) {
        DWORD pid{}; GetWindowThreadProcessId(worker, &pid);
        return worker && pid == explorer && IsWindowVisible(worker) &&
            !FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr);
    };
    HWND defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    if (defView) {
        for (HWND worker = FindWindowExW(progman, nullptr, L"WorkerW", nullptr); worker;
            worker = FindWindowExW(progman, worker, L"WorkerW", nullptr)) {
            if (shellWorker(worker)) return worker;
        }
    }
    for (HWND host = GetTopWindow(nullptr); host; host = GetWindow(host, GW_HWNDNEXT)) {
        if (!FindWindowExW(host, nullptr, L"SHELLDLL_DefView", nullptr)) continue;
        HWND worker = FindWindowExW(nullptr, host, L"WorkerW", nullptr);
        if (shellWorker(worker)) return worker;
    }
    return nullptr;
}
LRESULT CALLBACK wallpaperFadeProc(HWND window,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_NCCREATE)
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(
            reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    if(message==WM_NCHITTEST)return HTTRANSPARENT;
    if(message==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
    if(message==WM_ERASEBKGND)return 1;
    if(message!=WM_PAINT)return DefWindowProcW(window,message,w,l);
    PAINTSTRUCT paint{};
    const auto dc=BeginPaint(window,&paint);
    if(const auto buffer=CreateCompatibleDC(dc)){
        const auto bitmap=reinterpret_cast<HBITMAP>(GetWindowLongPtrW(window,GWLP_USERDATA));
        RECT bounds{};
        GetClientRect(window,&bounds);
        if(const auto old=SelectObject(buffer,bitmap);old&&old!=HGDI_ERROR){
            BitBlt(dc,0,0,width(bounds),height(bounds),buffer,0,0,SRCCOPY);
            SelectObject(buffer,old);
        }
        DeleteDC(buffer);
    }
    EndPaint(window,&paint);
    return 0;
}
LRESULT CALLBACK videoProc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(window, msg, w, l);
}
class EngineEvents final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFMediaEngineNotify> {
public:
    EngineEvents(HWND owner, HWND video) : owner_(owner), video_(video) {}
    STDMETHODIMP EventNotify(DWORD event, DWORD_PTR, DWORD detail) override {
        if (event == MF_MEDIA_ENGINE_EVENT_CANPLAY || event == MF_MEDIA_ENGINE_EVENT_ERROR ||
            event == MF_MEDIA_ENGINE_EVENT_ENDED || event == MF_MEDIA_ENGINE_EVENT_FIRSTFRAMEREADY)
            PostMessageW(owner_, WM_VIDEO, reinterpret_cast<WPARAM>(video_), MAKELPARAM(event, 0));
        if (event == MF_MEDIA_ENGINE_EVENT_ERROR) error_ = detail;
        return S_OK;
    }
private:
    HWND owner_, video_;
    DWORD error_{};
};
}
HWND DesktopHost::attach(HWND child, RECT display, HWND after) {
    HWND parent = findDesktopHost();
    if (!parent) return nullptr;
    SetLastError(0);
    // Windows hides the child for a moment, even when it is there already.
    if (GetAncestor(child, GA_PARENT) != parent && !SetParent(child, parent) && GetLastError() != 0) return nullptr;
    POINT origin{display.left, display.top};
    ScreenToClient(parent, &origin);
    if (!SetWindowPos(child, after, origin.x, origin.y, width(display), height(display), SWP_NOACTIVATE)) return nullptr;
    return parent;
}
HWND DesktopHost::icons() {
    findDesktopHost(); // Lets Explorer settle the layers first.
    const HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return nullptr;
    DWORD explorer{}, owner{};
    GetWindowThreadProcessId(progman, &explorer);
    for (HWND top = GetTopWindow(nullptr); top; top = GetWindow(top, GW_HWNDNEXT)) {
        if (!FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr)) continue;
        GetWindowThreadProcessId(top, &owner);
        if (owner == explorer) return top;
    }
    return nullptr;
}
void DesktopHost::inspect() {
    HWND host = findDesktopHost();
    log(host ? L"DesktopHost WorkerW available" : L"DesktopHost WorkerW unavailable");
    if (host) {
        RECT rect{}; GetWindowRect(host, &rect);
        log(L"DesktopHost parent=" + windowClassName(GetParent(host)) + L" area " +
            std::to_wstring(width(rect)) + L"x" + std::to_wstring(height(rect)));
    }
}
Wallpaper::Wallpaper(HWND owner) : owner_(owner) {}
Wallpaper::~Wallpaper() {
    cancelFade();
    close();
}
static HRESULT createDevice(ComPtr<ID3D11Device>& device) {
    constexpr UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    return D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
        D3D11_SDK_VERSION, &device, nullptr, nullptr);
}
bool Wallpaper::prepare(UINT message) {
    std::promise<ComPtr<ID3D11Device>> made;
    auto prepared = made.get_future();
    try {
        // Not std::async: it does not say that there is no thread, and then neither device nor message comes.
        preparing_ = std::jthread([owner = owner_, message, made = std::move(made)]() mutable {
            ComPtr<ID3D11Device> device;
            if (const HRESULT hr = createDevice(device); FAILED(hr)) log(L"Wallpaper device not prepared " + errorHex(hr));
            made.set_value(std::move(device));
            if (!PostMessageW(owner, message, 0, 0)) log(L"Wallpaper device ready; message failed");
        });
    } catch (const std::system_error&) { return false; }
    prepared_ = std::move(prepared);
    return true;
}
bool Wallpaper::open(const std::wstring& path, RECT monitor) {
    cancelFade();
    auto prepared = std::exchange(prepared_, {}); // Let go of at the end, whatever happens.
    close(); deviceLost_ = refused_ = false;
    auto fail = [&](const wchar_t* context, HRESULT result) {
        status_ = std::wstring(context) + L" " + errorHex(result);
        log(L"Wallpaper " + status_); close(); return false;
    };
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        status_ = L"動画ファイルが見つかりません"; return false;
    }
    WNDCLASSW wc{}; wc.hInstance = instance(); wc.lpszClassName = L"DesktopExtension.Video"; wc.lpfnWndProc = videoProc;
    RegisterClassW(&wc);
    HWND desktopHost = findDesktopHost();
    if (!desktopHost) return fail(L"デスクトップ接続不可", HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    child_ = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, wc.lpszClassName, L"Luardex Wallpaper",
        WS_CHILD | WS_CLIPSIBLINGS, 0, 0, width(monitor), height(monitor), desktopHost, nullptr, instance(), nullptr);
    if (!child_) return fail(L"壁紙ウィンドウ作成失敗", HRESULT_FROM_WIN32(GetLastError()));
    parent_ = DesktopHost::attach(child_, monitor);
    if (!parent_) return fail(L"デスクトップ接続失敗", HRESULT_FROM_WIN32(GetLastError()));
    HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    if (FAILED(hr)) return fail(L"Media Foundation 起動失敗", hr);
    started_ = true;
    if (prepared.valid()) device_ = prepared.get();
    if (!device_) hr = createDevice(device_);
    if (FAILED(hr)) return fail(L"GPU 動画デバイス作成失敗", hr);
    ComPtr<ID3D10Multithread> threading;
    if (SUCCEEDED(device_.As(&threading))) threading->SetMultithreadProtected(TRUE);
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    hr = device_.As(&dxgi);
    if (SUCCEEDED(hr)) hr = dxgi->GetAdapter(&adapter);
    if (SUCCEEDED(hr)) hr = adapter->GetParent(IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return fail(L"GPU 構成失敗", hr);
    DXGI_ADAPTER_DESC adapterInfo{}; adapter->GetDesc(&adapterInfo);
    log(L"Wallpaper D3D11 adapter " + std::wstring(adapterInfo.Description));
    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = width(monitor); description.Height = height(monitor);
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM; description.SampleDesc.Count = 1;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; description.BufferCount = 2;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = factory->CreateSwapChainForHwnd(device_.Get(), child_, &description, nullptr, nullptr, &swap_);
    if (FAILED(hr)) return fail(L"動画スワップチェーン作成失敗", hr);
    UINT token{};
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFMediaEngineClassFactory> engineFactory;
    hr = MFCreateDXGIDeviceManager(&token, &manager_);
    if (SUCCEEDED(hr)) hr = manager_->ResetDevice(device_.Get(), token);
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&attributes, 4);
    if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&engineFactory));
    if (FAILED(hr)) return fail(L"動画エンジン初期化に失敗", hr);
    auto notify = Microsoft::WRL::Make<EngineEvents>(owner_, child_);
    if (!notify) return fail(L"動画コールバック作成失敗", E_OUTOFMEMORY);
    attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get());
    attributes->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, manager_.Get());
    attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
    hr = engineFactory->CreateInstance(MF_MEDIA_ENGINE_REAL_TIME_MODE, attributes.Get(), &engine_);
    if (FAILED(hr)) return fail(L"動画デコード初期化に失敗", hr);
    wchar_t url[32768]{}; DWORD count = static_cast<DWORD>(std::size(url));
    if (FAILED(hr = UrlCreateFromPathW(path.c_str(), url, &count, 0))) return fail(L"動画ファイル指定が無効", hr);
    BSTR source = SysAllocString(url);
    if (!source) return fail(L"動画ファイル指定が無効", E_OUTOFMEMORY);
    engine_->SetMuted(TRUE); engine_->SetLoop(TRUE); engine_->SetPreload(MF_MEDIA_ENGINE_PRELOAD_AUTOMATIC);
    hr = engine_->SetSource(source);
    SysFreeString(source);
    if (FAILED(hr)) return fail(L"動画ファイルを開けません", hr);
    status_ = L"動画を準備中";
    log(L"Wallpaper host attached; Media Foundation D3D11 frame server");
    return true;
}
void Wallpaper::close() noexcept {
    try {
        if (frames_) {
            std::wstring result=L"Wallpaper submitted frames="+std::to_wstring(frames_);
            ComPtr<IMFMediaEngineEx> statistics;
            if(engine_&&SUCCEEDED(engine_.As(&statistics))){
                for(auto [key,label]:{std::pair{MF_MEDIA_ENGINE_STATISTIC_FRAMES_RENDERED,L", engine rendered="},
                                     std::pair{MF_MEDIA_ENGINE_STATISTIC_FRAMES_DROPPED,L", engine dropped="}}){
                    PROPVARIANT data{};
                    if(SUCCEEDED(statistics->GetStatistics(key,&data))){
                        if(data.vt==VT_UI4)result+=label+std::to_wstring(data.ulVal);
                        if(data.vt==VT_UI8)result+=label+std::to_wstring(data.uhVal.QuadPart);
                    }
                    PropVariantClear(&data);
                }
            }
            log(result);
        }
    } catch (...) {
        OutputDebugStringW(L"Wallpaper frame statistics could not be logged.\n");
    }
    prepared_ = {};
    preparing_ = {}; // Joins the previous preparation thread before releasing its resources.
    if (engine_) { engine_->Shutdown(); engine_.Reset(); }
    swap_.Reset(); manager_.Reset(); device_.Reset();
    if (child_ && IsWindow(child_)) DestroyWindow(child_);
    child_ = nullptr; parent_ = nullptr;
    if (started_) MFShutdown();
    started_ = loaded_ = failed_ = false; paused_ = true; resumeAt_ = frames_ = 0;
}
void Wallpaper::show(bool value) {
    if (child_ && IsWindow(child_)) ShowWindow(child_, value ? SW_SHOWNOACTIVATE : SW_HIDE);
}
bool Wallpaper::reconnect(RECT display) {
    if (!child_ || !IsWindow(child_)) return false;
    parent_ = DesktopHost::attach(child_, display);
    if (!parent_) { close(); status_ = L"デスクトップへの再接続に失敗"; return false; }
    return SUCCEEDED(swap_->ResizeBuffers(0, width(display), height(display), DXGI_FORMAT_UNKNOWN, 0));
}
bool Wallpaper::event(UINT event, DWORD) {
    if (!engine_) return false;
    if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
        ComPtr<IMFMediaError> error; engine_->GetError(&error);
        const HRESULT hr = error ? error->GetExtendedErrorCode() : E_FAIL;
        deviceLost_ = FAILED(device_->GetDeviceRemovedReason());
        refused_ = !deviceLost_ && !loaded_;
        status_ = L"動画を再生できません " + errorHex(hr);
        log(L"Wallpaper decode failure " + errorHex(hr));
        close(); return false;
    }
    if (event == MF_MEDIA_ENGINE_EVENT_CANPLAY && !loaded_) {
        loaded_ = engine_->HasVideo() != FALSE;
        if (!loaded_) { status_ = L"動画トラックがありません"; refused_ = true; close(); return false; }
        DWORD w{}, h{}; engine_->GetNativeVideoSize(&w, &h);
        log(L"Wallpaper can play " + std::to_wstring(w) + L"x" + std::to_wstring(h));
    }
    return loaded_;
}
void Wallpaper::updatePolicy(bool suspend, ULONGLONG now) {
    if (!loaded_ || !engine_) return;
    if (suspend) {
        resumeAt_ = now + 500;
        if (!paused_ && SUCCEEDED(engine_->Pause())) {
            paused_ = true; status_ = L"動画を一時停止中";
            log(L"Wallpaper paused; submitted frames=" + std::to_wstring(frames_));
        }
    } else if (paused_ && now >= resumeAt_ && SUCCEEDED(engine_->Play())) {
        paused_ = false; status_ = L"動画を再生中";
        log(L"Wallpaper playing");
    }
}
void Wallpaper::render() {
    if (!loaded_ || paused_ || !child_ || !IsWindow(child_)) return;
    LONGLONG pts{};
    HRESULT hr = engine_->OnVideoStreamTick(&pts);
    if (hr == S_FALSE) return; // No new frame yet.
    ComPtr<ID3D11Texture2D> frame;
    if (SUCCEEDED(hr)) hr = swap_->GetBuffer(0, IID_PPV_ARGS(&frame));
    if (SUCCEEDED(hr)) {
        RECT area{}; GetClientRect(child_, &area);
        DWORD vw{}, vh{}; engine_->GetNativeVideoSize(&vw, &vh);
        MFVideoNormalizedRect source{0, 0, 1, 1};
        if (vw && vh && height(area) && width(area)) {
            float viewport = static_cast<float>(width(area)) / height(area);
            float aspect = static_cast<float>(vw) / vh;
            if (aspect > viewport) { source.left = (1.0f - viewport / aspect) / 2; source.right -= source.left; }
            else { source.top = (1.0f - aspect / viewport) / 2; source.bottom -= source.top; }
        }
        MFARGB border{0, 0, 0, 255};
        hr = engine_->TransferVideoFrame(frame.Get(), &source, &area, &border);
        if (SUCCEEDED(hr)) hr = swap_->Present(0, 0);
    }
    if (SUCCEEDED(hr)) {
        if (++frames_ == 1) {
            show(true);
            log(L"Wallpaper first frame presented");
        }
    } else if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
        FAILED(device_->GetDeviceRemovedReason())) { // The error may name the call that failed, not the loss.
        status_ = L"GPU デバイスが切断されました " + errorHex(hr);
        log(L"Wallpaper device lost " + errorHex(hr)); close(); deviceLost_ = true;
    } else if (!failed_) {
        failed_ = true; // Once: the next frame may work, and there are many each second.
        log(L"Wallpaper frame failed " + errorHex(hr));
    }
}
bool Wallpaper::prepareFade(const std::wstring& path,RECT screen,DESKTOP_WALLPAPER_POSITION position,COLORREF color) {
    const int w=width(screen),h=height(screen);
    // A single old frame, kept only through the transition. Video, tiled and spanning images keep their normal path.
    if(w<=0||h<=0||static_cast<long long>(w)*h>16'000'000||position==DWPOS_TILE||position==DWPOS_SPAN)return false;
    Gdiplus::Image source(path.c_str());
    if(source.GetLastStatus()!=Gdiplus::Ok||!source.GetWidth()||!source.GetHeight())return false;
    constexpr wchar_t className[]=L"DesktopExtension.WallpaperFade";
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW type{};type.hInstance=instance;type.lpszClassName=className;type.lpfnWndProc=wallpaperFadeProc;
    if(!RegisterClassW(&type)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
    Gdiplus::Bitmap frame(w,h,PixelFormat32bppRGB);
    const Gdiplus::Color backdrop(GetRValue(color),GetGValue(color),GetBValue(color));
    const double sw=source.GetWidth(),sh=source.GetHeight();
    double sx=w/sw,sy=h/sh;
    if(position==DWPOS_CENTER)sx=sy=1.;
    else if(position==DWPOS_FIT)sx=sy=std::min(sx,sy);
    else if(position==DWPOS_FILL)sx=sy=std::max(sx,sy);
    const float drawWidth=static_cast<float>(sw*sx),drawHeight=static_cast<float>(sh*sy);
    {
        Gdiplus::Graphics graphics(&frame);
        graphics.Clear(backdrop);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if(graphics.DrawImage(&source,Gdiplus::RectF((w-drawWidth)/2,(h-drawHeight)/2,drawWidth,drawHeight))!=Gdiplus::Ok)
            return false;
    }
    if(frame.GetHBITMAP(backdrop,&fadeBitmap_)!=Gdiplus::Ok)return false;
    fadeWindow_=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        className,L"",WS_POPUP,0,0,w,h,nullptr,nullptr,instance,fadeBitmap_);
    if(!fadeWindow_)return false;
    SetWindowLongPtrW(fadeWindow_,GWL_STYLE,WS_CHILD);
    if(!DesktopHost::attach(fadeWindow_,screen)||!SetLayeredWindowAttributes(fadeWindow_,0,255,LWA_ALPHA))return false;
    ShowWindow(fadeWindow_,SW_SHOWNOACTIVATE);
    UpdateWindow(fadeWindow_);
    return true;
}

void Wallpaper::cancelFade() noexcept {
    if(fadeWindow_)DestroyWindow(std::exchange(fadeWindow_,nullptr));
    if(fadeBitmap_)DeleteObject(std::exchange(fadeBitmap_,nullptr));
    fadeStarted_=0;
}

void Wallpaper::advanceFade(ULONGLONG now) {
    constexpr auto duration=static_cast<ULONGLONG>(ui::motion::open);
    if(!fadeWindow_)return;
    const auto age=now-fadeStarted_;
    if(!fadeStarted_||age>=duration||!IsWindow(fadeWindow_)){cancelFade();return;}
    const auto alpha=static_cast<BYTE>(std::lround(255.*(1.-ui::ease(static_cast<double>(age)/duration))));
    if(!SetLayeredWindowAttributes(fadeWindow_,0,alpha,LWA_ALPHA))cancelFade();
}

HRESULT Wallpaper::staticImage(const std::wstring& path,HMONITOR monitor,bool animate) {
    cancelFade();
    ComPtr<IDesktopWallpaper> desktop;
    HRESULT hr = CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktop));
    if (FAILED(hr)) return hr;
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return E_INVALIDARG;
    UINT count{};
    hr = desktop->GetMonitorDevicePathCount(&count);
    if (FAILED(hr)) return hr;
    for (UINT i = 0; i < count; ++i) {
        PWSTR device{};
        if (FAILED(desktop->GetMonitorDevicePathAt(i, &device))) continue;
        RECT rect{};
        if (device && *device && desktop->GetMonitorRECT(device, &rect) == S_OK && EqualRect(&rect, &info.rcMonitor)) {
            if(animate&&!active()){
                PWSTR previous{};
                DESKTOP_WALLPAPER_POSITION position{};
                COLORREF color{};
                const bool known=desktop->GetWallpaper(device,&previous)==S_OK&&previous&&*previous&&!equal(path,previous)&&
                    SUCCEEDED(desktop->GetPosition(&position))&&SUCCEEDED(desktop->GetBackgroundColor(&color));
                const bool prepared=known&&prepareFade(previous,rect,position,color);
                CoTaskMemFree(previous);
                if(!prepared)cancelFade();
            }
            hr = desktop->SetWallpaper(device, path.c_str());
            if(SUCCEEDED(hr)&&fadeWindow_)fadeStarted_=ticks();
            else cancelFade();
            CoTaskMemFree(device);
            return hr;
        }
        CoTaskMemFree(device);
    }
    log(L"Wallpaper monitor unavailable; applying the image to all monitors");
    return desktop->SetWallpaper(nullptr, path.c_str());
}
}
