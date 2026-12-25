#pragma once
#include <windows.h>
#include <algorithm>
#include <span>

// Whether a window hides what lies on the desktop, from what can be read of it. Apart from any real window, so that
// it can be tested.
namespace dx {
struct CoverWindow {
    RECT bounds{};      // What is drawn of it, without the shadow.
    bool maximized{};
    bool fillsScreen{}; // It reaches all four edges of its monitor.
    bool translucent{}; // Layered with an alpha or a colour key, or the pointer goes through it.
    bool shaped{};      // Cut to a window region.
    bool cloaked{};     // On another virtual desktop, or kept by Windows without being shown.
    bool minimized{};   // Also while it is on its way there.
};
// Only a maximized window or one that fills its screen counts, and only one that nothing shows through.
inline bool windowHides(const CoverWindow& window) {
    return (window.maximized||window.fillsScreen)&&!window.translucent&&!window.shaped&&!window.cloaked&&
        !window.minimized;
}
// Whether one of them hides all of area, both on screen. Windows that only hide it together are not added up.
inline bool areaHidden(const RECT& area,std::span<const CoverWindow> windows) {
    return !IsRectEmpty(&area)&&std::any_of(windows.begin(),windows.end(),[&](const CoverWindow& window){
        return windowHides(window)&&window.bounds.left<=area.left&&window.bounds.top<=area.top&&
            window.bounds.right>=area.right&&window.bounds.bottom>=area.bottom;
    });
}
}
