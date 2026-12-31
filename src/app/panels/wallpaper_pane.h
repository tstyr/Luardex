#pragma once
// The pictures of the wallpaper page: a grid that scrolls. The pane draws all of it; the buttons take the input.
#include "core/common.h"
#include "app/panels/wallpaper_updates.h"
#include "services/wallpaper_library.h"
#include <memory>

namespace dx {
enum class WallpaperTab { history,gallery,favorites };
struct WallpaperPane {
    HWND window{},bar{};            // bar: the scroll bar.
    HWND star{},remove{};           // Over the tile under the pointer.
    std::vector<std::wstring> items;
    std::vector<HWND> tiles;        // One for every item, by place.
    int content{},scroll{},hover{-1},barGrab{};
    bool barDragging{};
    bool told{};                    // Windows has said what it shows since the page opened.
    std::shared_ptr<WallpaperUpdates> updates;
    std::shared_ptr<void> stopWatch; // An event: ends the thread that follows the wallpaper of Windows.
};
} // namespace dx
