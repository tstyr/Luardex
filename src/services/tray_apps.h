#pragma once
#include "core/common.h"

#include <cstdint>
#include <memory>

namespace dx {
struct TrayIconColors {
    COLORREF foreground{CLR_INVALID},backdrop{CLR_INVALID};
    bool keyedSurface{};
    bool operator==(const TrayIconColors&) const=default;
};

struct TrayIcon {
    TrayIcon(int width,int height,std::vector<std::uint32_t> pixels);
    ~TrayIcon();
    TrayIcon(const TrayIcon&)=delete;
    TrayIcon& operator=(const TrayIcon&)=delete;

    void draw(HDC target,RECT bounds,TrayIconColors colors={}) const;
    bool valid() const;
    bool sameImage(const TrayIcon& other) const;

private:
    int width_{},height_{};
    std::vector<std::uint32_t> pixels_;
    // These cached draw resources are used by the UI thread. Selection and snapshot comparison use immutable pixels.
    bool prepare(int w,int h,TrayIconColors colors) const;
    mutable HBITMAP bitmap_{};
    mutable int drawWidth_{},drawHeight_{};
    mutable TrayIconColors drawColors_;
};

struct TrayItem {
    std::wstring name,help;
    bool invokable{};
    std::vector<int> id;
    std::shared_ptr<const TrayIcon> icon;
    HWND source{};
    // Recorded by Windows but not shown on the taskbar. It cannot be invoked; the standard list of hidden
    // icons is opened for it instead.
    bool hidden{};
};

struct TraySnapshot {
    std::vector<TrayItem> items;
    bool available{};
};

struct TrayWorkerState;

class TrayApps {
public:
    ~TrayApps();
    TrayApps()=default;
    TrayApps(const TrayApps&)=delete;
    TrayApps& operator=(const TrayApps&)=delete;

    // The owner receives changed with wParam 1 for an unsuccessful explicit action.
    void start(HWND owner,UINT changed);
    void stop();
    void refresh();
    // Also reads the icons Windows recorded, to list the hidden ones. Meant for when the list opens.
    void refreshHidden();
    void invoke(const TrayItem& item);
    // Presses the standard "show hidden icons" button once the taskbar can be reached, for a short while.
    void openHiddenIcons();
    std::shared_ptr<const TraySnapshot> snapshot() const;

private:
    std::shared_ptr<TrayWorkerState> state_;
};
}
