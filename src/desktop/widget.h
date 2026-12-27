#pragma once
#include "core/common.h"
#include <optional>
namespace dx {
struct WidgetState {
    bool time{}, stats{}, weather{}, transparent{};
    int corner{}, opacity{94};
    std::wstring forecast, currentStats;
};
class WidgetHost {
public:
    ~WidgetHost();
    bool needsTick() const;
    bool update(RECT display, UINT dpi, const WidgetState& state);
    void clear();
    void relayout() { display_={}; retry_=0; } // The next update() places the window again.
    std::optional<RECT> area() const { // On screen, while it is shown.
        RECT box{};
        if(!window_||!IsWindowVisible(window_)||!GetWindowRect(window_,&box))return std::nullopt;
        return box;
    }
private:
    HWND window_{};
    UINT dpi_{96};
    RECT display_{};
    WidgetState state_;
    SYSTEMTIME shown_{};
    ULONGLONG retry_{};
    bool attachFailed();
    std::wstring clock_, date_; // As shown.
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    void paint(HWND hwnd);
};
}
