#pragma once
#include "core/common.h"

// Where the built-in widgets go. Each has a corner of its own; those that share one stand above each other.
namespace dx {
// Also the order in which they stand in one corner, from the top.
enum class BuiltInWidget : size_t { clock, weather, stats };
inline constexpr size_t builtInWidgetCount=3;
// The corners as the settings keep them: bit 0 is the right side, bit 1 the top.
inline constexpr int widgetCornerRight=1,widgetCornerTop=2;
inline constexpr int builtInWidgetWidth=255,builtInWidgetGap=12;           // DIP, as below.
inline constexpr int builtInWidgetEdge=24;                                 // From the edges of the display.
inline constexpr int builtInWidgetBelowBar=44,builtInWidgetAboveDock=49;   // On top of that, up and down.
inline constexpr std::array<int,builtInWidgetCount> builtInWidgetHeights{148,87,49};

struct WidgetTile { bool shown{}; int corner{}; };

// On screen, in pixels. One that is not shown gets an empty rectangle and leaves no gap.
inline std::array<RECT,builtInWidgetCount> stackWidgets(const RECT& display,UINT dpi,
    const std::array<WidgetTile,builtInWidgetCount>& tiles) {
    const auto px=[&](int value){return MulDiv(value,static_cast<int>(dpi),96);};
    const int wide=px(builtInWidgetWidth),gap=px(builtInWidgetGap),edge=px(builtInWidgetEdge);
    std::array<RECT,builtInWidgetCount> boxes{};
    for(int corner=0;corner<4;++corner){
        int total=0;
        for(size_t i=0;i<tiles.size();++i)
            if(tiles[i].shown&&tiles[i].corner==corner)total+=(total?gap:0)+px(builtInWidgetHeights[i]);
        const LONG left=(corner&widgetCornerRight)?display.right-wide-edge:display.left+edge;
        LONG top=(corner&widgetCornerTop)?display.top+edge+px(builtInWidgetBelowBar):
            display.bottom-total-edge-px(builtInWidgetAboveDock);
        for(size_t i=0;i<tiles.size();++i){
            if(!tiles[i].shown||tiles[i].corner!=corner)continue;
            const int high=px(builtInWidgetHeights[i]);
            boxes[i]={left,top,left+wide,top+high};
            top+=high+gap;
        }
    }
    return boxes;
}
}
