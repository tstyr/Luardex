#pragma once
#include "core/common.h"

// Where the built-in widgets go. Each has a corner of its own; those that share one stand above each other.
namespace dx {
// Also the order in which they stand in one corner, from the top.
enum class BuiltInWidget : size_t { clock, weather, stats, media };
inline constexpr size_t builtInWidgetCount=4;
// The corners as the settings keep them: bit 0 is the right side, bit 1 the top.
inline constexpr int widgetCornerRight=1,widgetCornerTop=2;
// In the order in which the settings page lists them, as the sizes: a dark or a light card, one in the accent colour, or
// only the text (kept for compatibility with existing settings and theme packs).
enum class WidgetLook : size_t { card, light, accent, clear };
inline constexpr size_t widgetLookKinds=4;
enum class WidgetSize : size_t { standard, compact, wide, large };
inline constexpr size_t widgetSizeCount=4;
inline constexpr int builtInWidgetWidth=255,builtInWidgetGap=12;           // DIP, as below. The width is the standard one.
inline constexpr std::array<SIZE,widgetSizeCount> builtInWidgetSizes{{{0,0},{148,148},{312,148},{312,312}}}; // But the first.
inline constexpr int builtInWidgetEdge=24;                                 // From the edges of the display.
inline constexpr int builtInWidgetBelowBar=44,builtInWidgetAboveDock=49;   // On top of that, up and down.
inline constexpr std::array<int,builtInWidgetCount> builtInWidgetHeights{148,87,49,108};

inline SIZE builtInWidgetSize(BuiltInWidget kind,WidgetSize size,UINT dpi) {
    const auto px=[&](int value){return MulDiv(value,static_cast<int>(dpi),96);};
    if(size==WidgetSize::standard)return {px(builtInWidgetWidth),px(builtInWidgetHeights[static_cast<size_t>(kind)])};
    const auto& given=builtInWidgetSizes[static_cast<size_t>(size)];
    return {px(given.cx),px(given.cy)};
}
// The size that comes closest to one drawn with the pointer, in DIP.
inline WidgetSize nearestWidgetSize(BuiltInWidget kind,SIZE wanted) {
    WidgetSize best{};
    LONG least=LONG_MAX;
    for(size_t i=0;i<widgetSizeCount;++i){
        const auto size=static_cast<WidgetSize>(i);
        const SIZE has=builtInWidgetSize(kind,size,96);
        const LONG away=std::abs(has.cx-wanted.cx)+std::abs(has.cy-wanted.cy);
        if(away<least){least=away;best=size;}
    }
    return best;
}
// The next larger or smaller one; the last of them stays.
inline WidgetSize nextWidgetSize(WidgetSize size,bool larger) {
    constexpr std::array order{WidgetSize::compact,WidgetSize::standard,WidgetSize::wide,WidgetSize::large};
    const auto at=std::find(order.begin(),order.end(),size)-order.begin();
    return order[static_cast<size_t>(std::clamp<ptrdiff_t>(at+(larger?1:-1),0,static_cast<ptrdiff_t>(order.size())-1))];
}

struct WidgetTile { BuiltInWidget kind{}; int corner{}; WidgetSize size{}; };

// A widget that has been moved leaves its corner, and those that stood there with it stay where they are: they would
// otherwise close the gap under the pointer. moved, and each of all: anything with automatic and corner. One that says it
// is not visible has no place yet, and keeps its corner.
template<class Draft,class Drafts>
void leaveWidgetCorner(Draft& moved,Drafts& all) {
    if(!moved.automatic)return;
    const int corner=moved.corner;
    for(auto& each:all){
        if constexpr(requires{each.visible;})if(!each.visible)continue;
        if(each.automatic&&each.corner==corner)each.automatic=false;
    }
}

// On screen, in pixels. The tiles of a corner stand in the order given, and go on in another column further in when
// they are too many for one.
inline std::vector<RECT> stackWidgets(const RECT& display,UINT dpi,const std::vector<WidgetTile>& tiles) {
    const auto px=[&](int value){return MulDiv(value,static_cast<int>(dpi),96);};
    const int gap=px(builtInWidgetGap),edge=px(builtInWidgetEdge);
    const LONG highest=display.top+edge+px(builtInWidgetBelowBar),lowest=display.bottom-edge-px(builtInWidgetAboveDock);
    std::vector<RECT> boxes(tiles.size());
    for(int corner=0;corner<4;++corner){
        std::vector<size_t> column;
        LONG inset=edge;
        int total=0,widest=0;
        const auto place=[&]{
            LONG top=(corner&widgetCornerTop)?highest:lowest-total;
            for(const size_t i:column){
                const SIZE size=builtInWidgetSize(tiles[i].kind,tiles[i].size,dpi);
                const LONG left=(corner&widgetCornerRight)?display.right-size.cx-inset:display.left+inset;
                boxes[i]={left,top,left+size.cx,top+size.cy};
                top+=size.cy+gap;
            }
            inset+=widest+gap;
            column.clear();
            total=widest=0;
        };
        for(size_t i=0;i<tiles.size();++i){
            if(tiles[i].corner!=corner)continue;
            const SIZE size=builtInWidgetSize(tiles[i].kind,tiles[i].size,dpi);
            if(!column.empty()&&total+gap+size.cy>lowest-highest)place();
            total+=(column.empty()?0:gap)+size.cy;
            widest=std::max(widest,static_cast<int>(size.cx));
            column.push_back(i);
        }
        place();
    }
    return boxes;
}
}
