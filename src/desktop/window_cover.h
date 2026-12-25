#pragma once
#include <windows.h>
#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Whether a window hides what lies on the desktop, from what can be read of it. Apart from any real window, so that
// it can be tested.
namespace dx {
struct CoverWindow {
    HWND window{};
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
// The first of them that hides all of area, both on screen, or null. Windows that only hide it together are not
// added up.
inline const CoverWindow* areaCover(const RECT& area,std::span<const CoverWindow> windows) {
    if(IsRectEmpty(&area))return nullptr;
    const auto found=std::find_if(windows.begin(),windows.end(),[&](const CoverWindow& window){
        return windowHides(window)&&window.bounds.left<=area.left&&window.bounds.top<=area.top&&
            window.bounds.right>=area.right&&window.bounds.bottom>=area.bottom;
    });
    return found==windows.end()?nullptr:&*found;
}
inline bool areaHidden(const RECT& area,std::span<const CoverWindow> windows) {
    return areaCover(area,windows)!=nullptr;
}
// As areaCover, for the window of a widget drawn at this scale. seenUnder is the window in front when the pointer
// last reached it: that the pointer did shows that it can be seen, so nothing counts until another window is the
// first one to cover it.
// A widget at the right or lower edge of the work area can reach past it, and so past a maximized window: its place
// is in whole DIP and widgetRoom rounds the area to the nearest one, up to half a DIP too far. That many pixels, one
// below 300%, need not be covered. The scale is in dots per inch, 96 being 100%.
inline const CoverWindow* widgetCover(RECT area,UINT scale,std::span<const CoverWindow> windows,HWND& seenUnder) {
    const LONG slack=static_cast<LONG>((scale+96)/192);
    area.right-=slack;
    area.bottom-=slack;
    const auto* cover=areaCover(area,windows);
    if(cover&&seenUnder&&cover->window==seenUnder)return nullptr;
    seenUnder=nullptr;
    return cover;
}
// The windows that hide, gathered from the top down. From the window of the desktop icons on a window is behind the
// desktop, as all are while it is shown in front of them, and hides nothing.
struct CoverList {
    std::vector<CoverWindow> windows;
    bool underDesktop{};
    void add(const CoverWindow& window) { if(!underDesktop&&windowHides(window))windows.push_back(window); }
};
// What the log says of a window that hides a widget: the name of its program, without the folder, or else the name
// of its class. Neither the title nor the path, which can tell what the user is doing.
inline std::wstring coverName(std::wstring_view programPath,std::wstring_view className) {
    const auto at=programPath.find_last_of(L"\\/");
    const auto file=at==std::wstring_view::npos?programPath:programPath.substr(at+1);
    return std::wstring(file.empty()?className:file);
}
// False for a window that has been named already. Only the latest are kept.
inline bool firstCover(std::vector<HWND>& named,HWND window) {
    if(std::find(named.begin(),named.end(),window)!=named.end())return false;
    if(named.size()>=32)named.erase(named.begin());
    named.push_back(window);
    return true;
}
}
