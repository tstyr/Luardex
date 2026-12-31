#pragma once
#include <windows.h>

namespace dx {
// Keeps a child window of a window on screen from painting while its controls are made and placed. Without it each
// new control paints itself at once, where it was made. The last image stays until the caller redraws the window.
// Not for a top-level window: DWM would show none for a frame, as WM_SETREDRAW takes WS_VISIBLE away meanwhile.
class RedrawHold {
public:
    explicit RedrawHold(HWND window):
        window_(window&&(GetWindowLongPtrW(window,GWL_STYLE)&WS_VISIBLE)?window:nullptr) {
        if(window_)SendMessageW(window_,WM_SETREDRAW,FALSE,0);
    }
    ~RedrawHold() {release();}
    RedrawHold(const RedrawHold&)=delete;
    RedrawHold& operator=(const RedrawHold&)=delete;
    void release() {
        if(window_&&IsWindow(window_))SendMessageW(window_,WM_SETREDRAW,TRUE,0);
        window_=nullptr;
    }
private:
    HWND window_{};
};
}
