#pragma once
#include "core/common.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <future>
#include <thread>

struct IMFDXGIDeviceManager;
struct IMFMediaEngine;

namespace dx {
class DesktopHost {
public:
    // Puts it into the desktop, above or below what is there already. Null when there is none.
    static HWND attach(HWND child, RECT display, HWND after = HWND_BOTTOM);
    // The top window that holds the desktop icons. A popup it owns takes clicks over the desktop, stays behind
    // the windows of applications and is still there after "show desktop". Null while there is no desktop.
    static HWND icons();
    static void inspect();
};
class Wallpaper {
public:
    // Creates the GPU device on another thread, for the next open(), and posts message to the owner when that is
    // done. Loading the driver takes 200 ms and more, in which the window thread would answer nothing. False if
    // there is no such thread; a device that fails is tried again by open().
    bool prepare(UINT message);
    // Whether that thread is done. Asked from time to time too: a message can get lost.
    bool prepared() const { return prepared_.valid() && prepared_.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }
    explicit Wallpaper(HWND owner);
    ~Wallpaper();
    bool open(const std::wstring& path, RECT monitor);
    void close() noexcept;
    void show(bool value);
    bool reconnect(RECT display);
    void updatePolicy(bool suspend, ULONGLONG now);
    void render();
    bool event(UINT event, DWORD detail);
    bool matches(HWND child) const { return child_ && child_ == child; }
    bool active() const { return child_ != nullptr; }
    // The player closed because the GPU device went away, not because of the file. Until the next open().
    bool deviceLost() const { return deviceLost_; }
    // The player closed because it can make nothing of the file. Until the next open().
    bool refused() const { return refused_; }
    bool paused() const { return paused_; }
    bool loaded() const { return loaded_; }
    std::wstring status() const { return status_; }
    HRESULT staticImage(const std::wstring& path,HMONITOR monitor,bool animate);
    void advanceFade(ULONGLONG now);
    void cancelFade() noexcept;
    bool fading() const { return fadeWindow_!=nullptr; }
private:
    HWND owner_{}, child_{}, parent_{};
    bool started_{}, loaded_{}, failed_{}, paused_{true}, deviceLost_{}, refused_{};
    ULONGLONG resumeAt_{}, frames_{};
    std::wstring status_;
    std::future<ComPtr<ID3D11Device>> prepared_;
    std::jthread preparing_;
    ComPtr<ID3D11Device> device_;
    ComPtr<IDXGISwapChain1> swap_;
    ComPtr<IMFDXGIDeviceManager> manager_;
    ComPtr<IMFMediaEngine> engine_;
    HWND fadeWindow_{};
    HBITMAP fadeBitmap_{};
    ULONGLONG fadeStarted_{};
    bool prepareFade(const std::wstring& path,RECT screen,DESKTOP_WALLPAPER_POSITION position,COLORREF color);
};
}
