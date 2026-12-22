#pragma once
#include "core/common.h"

// Where a plugin's widget goes on a work area. Everything is in DIP from its top left corner.
namespace dx {
inline constexpr int widgetMargin=16; // From the edges and between widgets.
inline constexpr int widgetGrid=16;   // Places and sizes chosen on screen are multiples of this.

// A place picked with the pointer or the keys: on the grid, and inside the work area.
inline POINT snapWidgetSpot(SIZE work,SIZE size,POINT wanted) {
    const auto snap=[](LONG value,LONG room){
        const LONG grid=(std::max<LONG>(0,value)+widgetGrid/2)/widgetGrid*widgetGrid;
        return std::clamp<LONG>(grid,0,std::max<LONG>(0,room));
    };
    return {snap(wanted.x,work.cx-size.cx),snap(wanted.y,work.cy-size.cy)};
}
// A size picked on screen: on the grid, within what a widget may declare and what is left of the work area.
inline SIZE snapWidgetSize(SIZE wanted,SIZE room) {
    const auto snap=[](LONG value,LONG low,LONG high,LONG left){
        const LONG grid=(std::max<LONG>(0,value)+widgetGrid/2)/widgetGrid*widgetGrid;
        return std::clamp<LONG>(grid,low,std::max(low,std::min(high,left)));
    };
    return {snap(wanted.cx,120,480,room.cx),snap(wanted.cy,48,480,room.cy)};
}

// The spot for a widget of this size: the first free one going down the right edge, then down each column to
// its left. With no room left it takes the top right corner and overlaps.
inline POINT freeWidgetSpot(SIZE work,SIZE size,const std::vector<RECT>& taken) {
    const auto clear=[&](const RECT& box){
        return std::none_of(taken.begin(),taken.end(),[&](const RECT& other){
            RECT grown=other,both{};
            InflateRect(&grown,widgetMargin-1,widgetMargin-1);
            return IntersectRect(&both,&grown,&box)!=FALSE;
        });
    };
    for(LONG x=work.cx-size.cx-widgetMargin;x>=widgetMargin;x-=size.cx+widgetMargin)
        for(LONG y=widgetMargin;y+size.cy+widgetMargin<=work.cy;y+=widgetMargin){
            const RECT box{x,y,x+size.cx,y+size.cy};
            if(clear(box))return {x,y};
        }
    return {std::max<LONG>(0,work.cx-size.cx-widgetMargin),widgetMargin};
}
// Brings a widget saved for a larger or another screen back inside the work area.
inline RECT keepWidgetInside(SIZE work,RECT box) {
    const LONG wide=std::min(box.right-box.left,work.cx),tall=std::min(box.bottom-box.top,work.cy);
    const LONG x=std::clamp<LONG>(box.left,0,work.cx-wide),y=std::clamp<LONG>(box.top,0,work.cy-tall);
    return {x,y,x+wide,y+tall};
}
}
