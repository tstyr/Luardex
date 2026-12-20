#pragma once
#include <windows.h>
#include <commctrl.h>

// How physical input maps onto the controls of a window.
namespace dx {
// The topmost shown, enabled child at a screen point, or null. The glass input window receives the
// pointer exactly where the content is color-keyed, and ChildWindowFromPointEx counts those pixels
// as outside the content, so the lookup goes by the children's rectangles.
inline HWND childAt(HWND parent, POINT screen) {
    for (auto child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        RECT bounds{};
        if ((GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) && IsWindowEnabled(child) &&
            GetWindowRect(child, &bounds) && PtInRect(&bounds, screen)) return child;
    }
    return nullptr;
}

// A BS_NOTIFY button reports the second press of a double-click as BN_DOUBLECLICKED and sends
// nothing on its release, so each code is one press. Focus notifications are not presses.
constexpr bool buttonPressed(int code) { return code == BN_CLICKED || code == BN_DOUBLECLICKED; }

// Five percentage points per notch. Keep the fractional part for high-resolution wheels.
constexpr int controlSliderWheelStep(int delta,int& remainder) {
    const int scaled=remainder+delta*5;
    remainder=scaled%WHEEL_DELTA;
    return scaled/WHEEL_DELTA;
}

// The media seek bar handles mouse drags itself and seeks on release. The native trackbar still
// handles the keys and the wheel; a wheel notch sends TB_THUMBPOSITION and nothing else.
constexpr bool seekRequested(int code) {
    return code == TB_LINEUP || code == TB_LINEDOWN || code == TB_PAGEUP || code == TB_PAGEDOWN ||
        code == TB_TOP || code == TB_BOTTOM || code == TB_THUMBPOSITION;
}
}
