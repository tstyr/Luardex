#pragma once
// The list of the notification panel: cards that the pane draws, in a height that follows them up to a limit and
// scrolls from there. Only the cells in sight have controls, which take the input.
#include "app/panels/notice_view.h"
#include "graphics/icon_images.h"
#include <map>
#include <mutex>

namespace dx {
struct NoticeSlot {
    std::wstring key;       // Of its cell.
    HWND main{};            // Opens the app or the stack, or closes the stack again.
    HWND close{};           // Closes what the cell stands for.
};
struct NoticePane {
    HWND window{},bar{};    // bar: the scroll bar.
    std::vector<NoticeCell> cells;
    std::vector<NoticeSlot> slots;
    std::set<std::wstring> expanded;    // Groups.
    std::map<NoticeKey,int> lines;      // Measuring a text is slow; the notice under a key stays the same.
    int content{},scroll{},hover{-1};
    int line{};             // The height of a line of the text, which follows the font.
    int barGrab{};
    bool barDragging{};
    bool hoverClose{};
    bool arranging{};       // Controls are being placed; the focus may move without the user.
    // The button and reading order already describe the destination. Only drawing uses these offsets.
    struct StackMotion {
        ULONGLONG started{};
        int previousContent{};
        std::vector<int> from;
    } stackMotion;
};
// The pictures of the apps, read off the UI thread. Kept only while they are on screen.
struct NoticeIcons {
    std::mutex lock;
    HWND owner{};
    std::map<std::wstring,std::shared_ptr<const DockImages::Image>> ready; // By source; null: there is none.
};
} // namespace dx
