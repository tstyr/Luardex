#pragma once
#include "core/common.h"
namespace dx {
struct WidgetState {
    bool time{}, stats{}, weather{}, transparent{};
    int corner{}, opacity{94};
    std::wstring forecast, currentStats;
};
class WidgetHost {
public:
    ~WidgetHost();
    bool update(RECT display, UINT dpi, const WidgetState& state);
    void clear();
    void relayout() { display_={}; } // The next update() places the window again.
private:
    HWND window_{};
    UINT dpi_{96};
    RECT display_{};
    WidgetState state_;
    static LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    void paint(HWND hwnd);
};
}
