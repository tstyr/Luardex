#pragma once
#include <windows.h>
#include <commctrl.h>

// How physical input maps onto the controls of a window.
namespace dx {
// A child with this property holds controls of its own, which are found instead of it.
inline constexpr wchar_t inputContainer[]=L"DesktopExtension.InputContainer";

// The topmost shown, enabled child at a screen point, or null. The glass input window receives the
// pointer exactly where the content is color-keyed, and ChildWindowFromPointEx counts those pixels
// as outside the content, so the lookup goes by the children's rectangles.
inline HWND childAt(HWND parent, POINT screen) {
    for (auto child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        RECT bounds{};
        if ((GetWindowLongPtrW(child, GWL_STYLE) & WS_VISIBLE) && IsWindowEnabled(child) &&
            GetWindowRect(child, &bounds) && PtInRect(&bounds, screen)) {
            if (GetPropW(child, inputContainer))
                if (const auto inner = childAt(child, screen)) return inner;
            return child;
        }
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

// A horizontal trackbar natively lowers its value for Up, Page Up and a wheel turned up. With this
// style they raise it. Vertical ones are scroll bars here, where Down goes down the page.
constexpr DWORD sliderStyle(DWORD style) { return style & TBS_VERT ? style : style | TBS_DOWNISLEFT; }

// Where a slider's knob is drawn for a position, and which position a point on its line stands for.
inline int sliderKnobX(int left, int right, int low, int high, int position) {
    return high > low && right > left ? left + MulDiv(right - left, position - low, high - low) : left;
}
inline int sliderPositionAt(int left, int right, int low, int high, int x) {
    if (high <= low || right <= left) return low;
    const int within = x < left ? left : x > right ? right : x;
    return low + MulDiv(within - left, high - low, right - left);
}

// How far a press keeps from the knob's centre while dragging. A press near the knob takes hold of it
// where it is; anywhere else the knob comes to the pointer.
constexpr int sliderGrabOffset(int x, int knob, int reach) {
    const int offset = x - knob;
    return offset >= -reach && offset <= reach ? offset : 0;
}

// The media seek bar handles mouse drags itself and seeks on release. The native trackbar still
// handles the keys and the wheel; a wheel notch sends TB_THUMBPOSITION and nothing else.
constexpr bool seekRequested(int code) {
    return code == TB_LINEUP || code == TB_LINEDOWN || code == TB_PAGEUP || code == TB_PAGEDOWN ||
        code == TB_TOP || code == TB_BOTTOM || code == TB_THUMBPOSITION;
}
}
