#pragma once
// What the windows of the shell tell assistive tools and UI automation. Nothing here runs until such a client asks.
#include "core/common.h"
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace dx {
// What a window adds to what Windows says of it.
struct AccessibleTraits {
    std::wstring name; // Empty: the window text.
    LONG role{};       // ROLE_SYSTEM_*, or 0 for the usual one.
    LONG states{};     // STATE_SYSTEM_*, added to the usual ones.
    std::wstring value; // Empty: the usual one, which for a trackbar is its position.
};
// Text that is only painted, and where, in client pixels.
struct AccessibleText {
    std::wstring text;
    RECT area{};
};
struct AccessibleReaders {
    std::function<AccessibleTraits(HWND)> traits;
    std::function<std::vector<AccessibleText>(HWND)> texts;
};
// The vertical scroll position of a window, in pixels.
struct AccessibleScroll {
    int position{}, view{}, extent{}, line{};
    int maximum() const { return std::max(0, extent - view); }
};
struct AccessibleScroller {
    std::function<AccessibleScroll(HWND)> read;
    std::function<void(HWND, int)> move;
};

// These answer WM_GETOBJECT, or return nothing when it asks for something else. The first serves MSAA clients and,
// through Windows, UI Automation; the last two serve UI Automation alone, with a pattern Windows has no way to know.
// The readers run on the window's own thread, and never after the window is gone.
std::optional<LRESULT> answerAccessible(HWND window, WPARAM w, LPARAM l, const AccessibleReaders& readers);
// For a window that lies over another and takes its input: what is at a point is what the other has there.
std::optional<LRESULT> answerCover(HWND window, HWND covered, WPARAM w, LPARAM l);
std::optional<LRESULT> answerScroll(HWND window, WPARAM w, LPARAM l, const AccessibleScroller& scroller);
// For a trackbar: a value set through it reaches the parent, as one set by hand does.
std::optional<LRESULT> answerSlider(HWND window, WPARAM w, LPARAM l);
// What the positions of a trackbar stand for. The last one is the maximum, even when the step before it is shorter.
struct SliderRange { double minimum{}, maximum{}, step{1}; };
// answerSlider() then speaks of these values and not of positions. Goes with the control.
void rangeSlider(HWND slider, const SliderRange& range);
// An owner-drawn button can lose the native provider for its role and action.
std::optional<LRESULT> answerButton(HWND window, WPARAM w, LPARAM l);
// An owner-drawn Edit can lose the native UI Automation wrapper while keeping its Win32 input behavior.
std::optional<LRESULT> answerEdit(HWND window, WPARAM w, LPARAM l,
    const std::function<std::wstring(HWND)>& name);

// Names a control that has no text of its own to go by, such as a slider or a list. An empty name takes it back,
// which has to happen before the control is destroyed.
void nameControl(HWND control, const std::wstring& name);
} // namespace dx
