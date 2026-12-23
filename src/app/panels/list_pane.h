#pragma once
// The list that makes up a page of the control panel: headings and rows with a button at the end, in a height that
// follows the rows up to a limit and scrolls from there. The pane draws all of it; the buttons only take the input.
#include "app/panels/list_layout.h"

namespace dx {
struct ListPane {
    HWND window{},bar{};            // bar: the scroll bar.
    std::vector<ListRow> rows;
    std::vector<ListPlace> places;
    std::vector<HWND> buttons;      // One for every row; null where there is nothing to do.
    std::wstring empty;             // Said in place of the rows.
    std::vector<ListRow> next;      // Came while the scroll bar was held.
    bool waiting{};
    int content{},scroll{},hover{-1},barGrab{};
    bool barDragging{};
};
} // namespace dx
