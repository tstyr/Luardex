#pragma once
#include "core/common.h"
#include <optional>
#include <utility>

// Where a plugin's widget goes on a work area. Everything is in DIP from its top left corner.
namespace dx {
inline constexpr int widgetMargin=16; // From the edges and between widgets.
inline constexpr int widgetGrid=16;   // Places and sizes chosen on screen are multiples of this.
// The sizes a widget may declare and be given.
inline constexpr int widgetNarrowest=120,widgetShortest=48,widgetLargest=480;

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
    return {snap(wanted.cx,widgetNarrowest,widgetLargest,room.cx),snap(wanted.cy,widgetShortest,widgetLargest,room.cy)};
}

// The spot for a widget of this size: the first free one going down the right edge, then down each column to
// its left. Where only a narrower gap is left it goes in there, as far from the others as that allows. With no room
// left it takes the top right corner and overlaps.
inline POINT freeWidgetSpot(SIZE work,SIZE size,const std::vector<RECT>& taken) {
    const auto apart=[&](const RECT& box,int distance){
        return std::none_of(taken.begin(),taken.end(),[&](const RECT& other){
            RECT grown=other,both{};
            InflateRect(&grown,distance,distance);
            return IntersectRect(&both,&grown,&box)!=FALSE;
        });
    };
    const auto clear=[&](const RECT& box){return apart(box,widgetMargin-1);};
    for(LONG x=work.cx-size.cx-widgetMargin;x>=widgetMargin;x-=size.cx+widgetMargin)
        for(LONG y=widgetMargin;y+size.cy+widgetMargin<=work.cy;y+=widgetMargin){
            const RECT box{x,y,x+size.cx,y+size.cy};
            if(clear(box))return {x,y};
        }
    // Different sizes can leave a gap between the regular columns or rows. Slide any
    // fitting box right and then up until it meets a margin: both coordinates then
    // come from an edge below. Check only those corners, independent of display size.
    const POINT corner{std::max<LONG>(0,work.cx-size.cx-widgetMargin),std::clamp<LONG>(work.cy-size.cy,0,widgetMargin)};
    for(int margin=widgetMargin;margin>=0;--margin){
        // On a screen with less room than the margins only those to the edges give way.
        if(margin==widgetMargin-1&&clear({corner.x,corner.y,corner.x+size.cx,corner.y+size.cy}))break;
        const LONG right=work.cx-size.cx-margin,bottom=work.cy-size.cy-margin;
        if(right<margin||bottom<margin)continue;
        std::vector<LONG> columns{right},rows{margin};
        for(const auto& other:taken){
            const LONG x=other.left-margin-size.cx,y=other.bottom+margin;
            if(x>=margin&&x<right)columns.push_back(x);
            if(y>margin&&y<=bottom)rows.push_back(y);
        }
        std::sort(columns.rbegin(),columns.rend());
        std::sort(rows.begin(),rows.end());
        for(const auto x:columns)
            for(const auto y:rows)
                if(apart({x,y,x+size.cx,y+size.cy},margin==widgetMargin?margin-1:margin))return {x,y};
    }
    return corner;
}
// Along one edge of the work area, or in its middle; the other axis stays. covered is what the bar hides at the top.
enum class WidgetEdge { left,centre,right,top,middle,bottom };
inline POINT widgetEdgeSpot(SIZE work,SIZE size,POINT at,WidgetEdge edge,LONG covered=0) {
    const LONG across=work.cx-size.cx,down=work.cy-size.cy;
    switch(edge){
    case WidgetEdge::left:at.x=widgetMargin;break;
    case WidgetEdge::centre:at.x=across/2;break;
    case WidgetEdge::right:at.x=across-widgetMargin;break;
    case WidgetEdge::top:at.y=covered+widgetMargin;break;
    case WidgetEdge::middle:at.y=(covered+down)/2;break;
    case WidgetEdge::bottom:at.y=down-widgetMargin;break;
    }
    return {std::clamp<LONG>(at.x,0,std::max<LONG>(0,across)),std::clamp<LONG>(at.y,0,std::max<LONG>(0,down))};
}
// Brings a widget saved for a larger or another screen back inside the work area.
inline RECT keepWidgetInside(SIZE work,RECT box) {
    const LONG wide=std::min(box.right-box.left,work.cx),tall=std::min(box.bottom-box.top,work.cy);
    const LONG x=std::clamp<LONG>(box.left,0,work.cx-wide),y=std::clamp<LONG>(box.top,0,work.cy-tall);
    return {x,y,x+wide,y+tall};
}

// Moves a window back inside a work area, both on screen. One that fits stays where it is.
inline RECT keepWidgetWithin(const RECT& work,RECT box) {
    OffsetRect(&box,-work.left,-work.top);
    RECT inside=keepWidgetInside({work.right-work.left,work.bottom-work.top},box);
    OffsetRect(&inside,work.left,work.top);
    return inside;
}

// Whether a widget placed in one work area belongs elsewhere now that the area is another. Places are counted from
// its upper left corner, which moves with the height of the top bar. The Dock and the taskbar come and go at the
// other edges: a widget does not give way to them again and again, but one that did goes back once there is room.
inline bool widgetPlaceOutdated(const RECT& placed,const RECT& now) {
    return now.left!=placed.left||now.top!=placed.top||now.right>placed.right||now.bottom>placed.bottom;
}

// A change of the displays asks for a new placement. Whichever placement comes first answers it, and only that
// one: the one the timer was set for, or another that got there before it.
class WidgetDisplayChange {
public:
    void ask(){asked=true;}
    bool pending() const {return asked;}
    bool take(){return std::exchange(asked,false);}
private:
    bool asked{};
};

// Which way an arrangement was asked for. The other one keeps the value it has.
struct WidgetAxes { bool across{true},down{true}; };

// Lining up with the other widgets and the work area while arranging. The nearest mark within this distance
// wins over the grid.
inline constexpr int widgetSnapReach=8;
// Where a widget went, and what it lines up with there: columns are the x of upright lines, rows the y of
// level ones, both in DIP.
struct WidgetSpotSnap { POINT spot{}; std::vector<LONG> columns,rows; };
struct WidgetSizeSnap { SIZE size{}; std::vector<LONG> columns,rows; };

namespace widget_snap {
struct Mark { LONG value,line; }; // What the moving side would be, and where that line is.
// The mark nearest to wanted within reach, among those the widget may take.
inline std::optional<LONG> nearest(const std::vector<Mark>& marks,LONG wanted,LONG low,LONG high) {
    std::optional<LONG> found;
    for(const auto& mark:marks){
        const LONG away=std::abs(mark.value-wanted);
        if(mark.value<low||mark.value>high||away>widgetSnapReach)continue;
        if(!found||away<std::abs(*found-wanted))found=mark.value; // A tie keeps the earlier mark.
    }
    return found;
}
// Every line that holds where the widget ended up, however it got there.
inline std::vector<LONG> lines(const std::vector<Mark>& marks,LONG value) {
    std::vector<LONG> result;
    for(const auto& mark:marks)
        if(mark.value==value&&std::find(result.begin(),result.end(),mark.line)==result.end())
            result.push_back(mark.line);
    return result;
}
}

// A place for a widget of this size: its edges and centre line up with those of the others and of the work
// area, or it stands widgetMargin beside another one; otherwise on the grid. Loose takes the place as it is.
inline WidgetSpotSnap alignWidgetSpot(SIZE work,SIZE size,POINT wanted,const std::vector<RECT>& others,
    bool loose=false,WidgetAxes axes={}) {
    const LONG right=std::max<LONG>(0,work.cx-size.cx),bottom=std::max<LONG>(0,work.cy-size.cy);
    const POINT inside{std::clamp<LONG>(wanted.x,0,right),std::clamp<LONG>(wanted.y,0,bottom)};
    if(loose)return {inside,{},{}};
    const auto axis=[&](LONG RECT::* low,LONG RECT::* high,LONG extent,LONG room){
        std::vector<widget_snap::Mark> marks;
        for(const auto& other:others){
            const LONG from=other.*low,to=other.*high;
            marks.push_back({from,from});
            marks.push_back({to-extent,to});
            marks.push_back({(from+to-extent)/2,(from+to)/2});
            marks.push_back({to+widgetMargin,to+widgetMargin});
            marks.push_back({from-widgetMargin-extent,from-widgetMargin});
        }
        marks.push_back({0,0});
        marks.push_back({room-extent,room});
        marks.push_back({(room-extent)/2,room/2});
        return marks;
    };
    const auto columns=axis(&RECT::left,&RECT::right,size.cx,work.cx);
    const auto rows=axis(&RECT::top,&RECT::bottom,size.cy,work.cy);
    const POINT grid=snapWidgetSpot(work,size,wanted);
    WidgetSpotSnap result;
    result.spot={axes.across?widget_snap::nearest(columns,wanted.x,0,right).value_or(grid.x):inside.x,
        axes.down?widget_snap::nearest(rows,wanted.y,0,bottom).value_or(grid.y):inside.y};
    if(axes.across)result.columns=widget_snap::lines(columns,result.spot.x);
    if(axes.down)result.rows=widget_snap::lines(rows,result.spot.y);
    return result;
}

// The same for the right and lower edge of a widget that is sized from its upper left corner.
inline WidgetSizeSnap alignWidgetSize(SIZE work,POINT corner,SIZE wanted,const std::vector<RECT>& others,
    bool loose=false,WidgetAxes axes={}) {
    const SIZE room{work.cx-corner.x,work.cy-corner.y};
    const auto most=[](LONG low,LONG left){return std::max(low,std::min<LONG>(widgetLargest,left));};
    const LONG widest=most(widgetNarrowest,room.cx),tallest=most(widgetShortest,room.cy);
    if(loose)return {{axes.across?std::clamp<LONG>(wanted.cx,widgetNarrowest,widest):wanted.cx,
        axes.down?std::clamp<LONG>(wanted.cy,widgetShortest,tallest):wanted.cy},{},{}};
    const auto axis=[&](LONG RECT::* low,LONG RECT::* high,LONG start,LONG edge){
        std::vector<widget_snap::Mark> marks;
        const auto add=[&](LONG line){marks.push_back({line-start,line});};
        for(const auto& other:others){
            add(other.*high);
            add((other.*low+other.*high)/2);
            add(other.*low-widgetMargin);
        }
        add(edge);
        add(edge/2);
        return marks;
    };
    const auto columns=axis(&RECT::left,&RECT::right,corner.x,work.cx);
    const auto rows=axis(&RECT::top,&RECT::bottom,corner.y,work.cy);
    const SIZE grid=snapWidgetSize(wanted,room);
    WidgetSizeSnap result;
    result.size={axes.across?widget_snap::nearest(columns,wanted.cx,widgetNarrowest,widest).value_or(grid.cx):wanted.cx,
        axes.down?widget_snap::nearest(rows,wanted.cy,widgetShortest,tallest).value_or(grid.cy):wanted.cy};
    if(axes.across)result.columns=widget_snap::lines(columns,result.size.cx);
    if(axes.down)result.rows=widget_snap::lines(rows,result.size.cy);
    return result;
}

// Writing an arrangement into a saved place: anything with monitor, x, y, width and height.
// On the same display an axis that was not asked for keeps what is saved.
template<class Placement>
void moveWidgetPlace(Placement& placed,const std::wstring& monitor,POINT spot,WidgetAxes axes={}) {
    const bool elsewhere=placed.monitor!=monitor;
    placed.monitor=monitor;
    if(axes.across||elsewhere)placed.x=spot.x;
    if(axes.down||elsewhere)placed.y=spot.y;
}
// shown is where the widget is on screen. That becomes the place along the asked axes, unless the widget is only
// here while its display is away (connected false): then only the size is changed.
template<class Placement>
void sizeWidgetPlace(Placement& placed,const RECT& shown,SIZE size,WidgetAxes axes,bool connected) {
    const bool wider=axes.across&&size.cx!=placed.width,taller=axes.down&&size.cy!=placed.height;
    if(!wider&&!taller)return;
    if(connected){
        if(axes.across)placed.x=shown.left;
        if(axes.down)placed.y=shown.top;
    }
    if(wider)placed.width=size.cx;
    if(taller)placed.height=size.cy;
}

// Between the pixels of a work area and DIP from its upper left corner. The scale is in dots per inch, 96
// being 100%, and includes the interface scale of the settings.
inline SIZE widgetRoom(const RECT& work,UINT scale) {
    return {MulDiv(static_cast<int>(work.right-work.left),96,static_cast<int>(scale)),
        MulDiv(static_cast<int>(work.bottom-work.top),96,static_cast<int>(scale))};
}
inline RECT widgetPixels(const RECT& work,const RECT& spot,UINT scale) {
    const auto at=[&](LONG dip){return static_cast<LONG>(MulDiv(static_cast<int>(dip),static_cast<int>(scale),96));};
    return {work.left+at(spot.left),work.top+at(spot.top),work.left+at(spot.right),work.top+at(spot.bottom)};
}
inline POINT widgetDip(const RECT& work,POINT pixel,UINT scale) {
    return {MulDiv(static_cast<int>(pixel.x-work.left),96,static_cast<int>(scale)),
        MulDiv(static_cast<int>(pixel.y-work.top),96,static_cast<int>(scale))};
}
// Where the upper left corner of a dragged widget goes, on screen. box is where it was when the drag began at
// from. On a display of another scale the pointer keeps its hold on the same part of the widget.
inline POINT widgetDragOrigin(POINT cursor,POINT from,const RECT& box,UINT fromScale,UINT toScale) {
    const auto held=[&](LONG pixels){
        return static_cast<LONG>(MulDiv(static_cast<int>(pixels),static_cast<int>(toScale),static_cast<int>(fromScale)));
    };
    return {cursor.x-held(from.x-box.left),cursor.y-held(from.y-box.top)};
}
}
