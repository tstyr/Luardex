#pragma once
#include "core/common.h"
#include "desktop/widget_picture.h"
#include "graphics/motion_stage.h"
#include <optional>
#include <vector>

namespace dx {
// What a widget says now. The clock takes the time itself.
WidgetContent widgetContent(BuiltInWidget kind,WidgetSize size,const WidgetContent& given);
// A widget to show.
struct WidgetItem {
    std::wstring id;
    BuiltInWidget kind{};
    WidgetLook look{};
    int opacity{94};
    int corner{};      // Where it stands with the others,
    struct Spot { RECT box{}; UINT dpi{96}; }; // On screen, in pixels.
    std::optional<Spot> spot; // unless it has a place of its own.
    WidgetContent content; // The weather and the CPU and RAM; the clock takes the time itself.
    WidgetSize size{};
};
using WidgetItems=std::vector<WidgetItem>; // Those that share a corner stand in this order.

// One built-in widget: a window on the desktop that is placed, painted and brought back on its own.
class WidgetWindow {
public:
    WidgetWindow()=default;
    WidgetWindow(const WidgetWindow&)=delete; // Its window keeps a pointer to it.
    WidgetWindow& operator=(const WidgetWindow&)=delete;
    ~WidgetWindow(){clear();}
    // False when the desktop did not take the window. It is tried again after a while.
    bool update(const WidgetStyle& style,const RECT& box,int opacity,WidgetContent content);
    void clear();
    void hide(){if(window_)ShowWindow(window_,SW_HIDE);}
    void relayout(){anew_=true;retry_=0;} // The next update() looks for the desktop again.
    bool visible() const {return window_&&IsWindowVisible(window_);}
    bool due() const {return ticks()>=retry_;}
    std::optional<RECT> area() const; // On screen, while it is shown.
    UINT dpi() const {return style_.dpi;}
    bool ticking() const {return content_.media&&content_.media->playing&&content_.media->hasTimeline;}
    unsigned pictures() const {return pictures_;} // Drawn so far, for the tests.
private:
    HWND window_{},parent_{};
    ui::WindowPicture picture_;
    bool anew_{true}; // The desktop may be another one than parent_.
    WidgetStyle style_;
    RECT box_{};
    int opacity_{};
    WidgetContent content_; // As shown. A change of them is a reason to draw.
    unsigned pictures_{};
    ULONGLONG retry_{};
    bool attachFailed();
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    bool place(const RECT& box);
    bool present();
};

class WidgetHost {
public:
    bool needsTick() const;
    bool update(RECT display,UINT dpi,const WidgetItems& items,const std::wstring& face={},COLORREF accent={},
        const std::optional<WidgetContrast>& contrast={});
    void clear();
    // While they are arranged others stand in for them. They keep their windows, and update() shows them again.
    void conceal();
    void relayout(){for(auto& each:shown_)each.window->relayout();}
    unsigned pictures(const std::wstring& id) const;
    std::vector<RECT> areas() const; // One for each that is on screen.
    std::optional<WidgetItem::Spot> spot(const std::wstring& id) const; // Of one, while it is.
private:
    struct Shown {
        std::wstring id;
        BuiltInWidget kind{};
        std::unique_ptr<WidgetWindow> window;
    };
    std::vector<Shown> shown_; // As last asked for.
    bool concealed_{};
    bool asked_{};             // Not before the first tick after the start.
    RECT display_{};
    SYSTEMTIME time_{}; // That the clock shows.
};
}
