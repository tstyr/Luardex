#pragma once
#include "core/common.h"
#include "desktop/window_cover.h"
#include <shobjidl.h>

namespace dx {
struct WindowEntry {
    HWND hwnd{};
    std::wstring title;
    std::wstring path;
    RECT bounds{};
    bool followsWorkArea{}; // Maximized or snapped: Windows resizes it with the work area.
};
class WindowTracker {
public:
    void start(HWND target);
    void stop();
    void refresh();
    // Whether an event of another program's window can change the list, or what covers the screen.
    bool concerns(DWORD event, HWND window) const;
    // ignoreFollowing: such a window moves out of the way once its work area shrinks.
    bool overlaps(RECT area, bool ignoreFollowing = false) const;
    bool fullscreen(HWND foreground) const;
    // The program paths of every window a person could switch to, on any virtual desktop, minimized ones
    // included. Unlike entries(), a program stays here until its last window is gone.
    std::vector<std::wstring> programs() const;
    const std::vector<WindowEntry>& entries() const { return entries_; }
    // The windows that hide what is under them, as of the last refresh. None below the desktop: while it is shown
    // in front of the windows, nothing is hidden.
    const std::vector<CoverWindow>& covers() const { return covers_.windows; }
    ~WindowTracker() { stop(); }
private:
    std::vector<WindowEntry> entries_;
    CoverList covers_;
    ComPtr<IVirtualDesktopManager> desktops_;
    std::vector<HWINEVENTHOOK> hooks_;
};
// What windowHides() looks at. bounds: what is drawn of the window, without its shadow.
CoverWindow coverWindow(HWND window, const RECT& bounds);
// Whether a minimized window belongs in the Dock, as far as its styles tell.
bool minimizedApp(HWND window);
// Whether this window holds the icons of the desktop.
bool holdsDesktopIcons(HWND window, std::wstring_view className);
bool knownGame(HWND foreground, const std::wstring& include, const std::wstring& exclude);
}
