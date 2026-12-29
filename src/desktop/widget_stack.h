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

inline SIZE builtInWidgetSize(BuiltInWidget kind,UINT dpi) {
    const auto px=[&](int value){return MulDiv(value,static_cast<int>(dpi),96);};
    return {px(builtInWidgetWidth),px(builtInWidgetHeights[static_cast<size_t>(kind)])};
}

struct WidgetTile { BuiltInWidget kind{}; int corner{}; };

// A widget that has been moved leaves its corner, and those that stood there with it stay where they are: they would
// otherwise close the gap under the pointer. moved, and each of all: anything with automatic and corner.
template<class Draft,class Drafts>
void leaveWidgetCorner(Draft& moved,Drafts& all) {
    if(!moved.automatic)return;
    const int corner=moved.corner;
    for(auto& each:all)if(each.automatic&&each.corner==corner)each.automatic=false;
}

// On screen, in pixels. The tiles of a corner stand in the order given.
inline std::vector<RECT> stackWidgets(const RECT& display,UINT dpi,const std::vector<WidgetTile>& tiles) {
    const auto px=[&](int value){return MulDiv(value,static_cast<int>(dpi),96);};
    const int wide=px(builtInWidgetWidth),gap=px(builtInWidgetGap),edge=px(builtInWidgetEdge);
    std::vector<RECT> boxes(tiles.size());
    for(int corner=0;corner<4;++corner){
        int total=0;
        for(const auto& tile:tiles)
            if(tile.corner==corner)total+=(total?gap:0)+builtInWidgetSize(tile.kind,dpi).cy;
        const LONG left=(corner&widgetCornerRight)?display.right-wide-edge:display.left+edge;
        LONG top=(corner&widgetCornerTop)?display.top+edge+px(builtInWidgetBelowBar):
            display.bottom-total-edge-px(builtInWidgetAboveDock);
        for(size_t i=0;i<tiles.size();++i){
            if(tiles[i].corner!=corner)continue;
            const int high=builtInWidgetSize(tiles[i].kind,dpi).cy;
            boxes[i]={left,top,left+wide,top+high};
            top+=high+gap;
        }
    }
    return boxes;
}
}
