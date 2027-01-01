#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace dx {
// Places controls of one window together. Nothing is drawn meanwhile: the caller paints once when all of them have
// their place. One that is already there is left alone.
class ControlMoves {
public:
    explicit ControlMoves(HWND parent): parent_(parent) {}
    void add(HWND control,int x,int y,int w,int h) {
        if(!control)return;
        const RECT next{x,y,x+std::max(1,w),y+std::max(1,h)};
        RECT now{};
        GetWindowRect(control,&now);
        MapWindowPoints(HWND_DESKTOP,parent_,reinterpret_cast<POINT*>(&now),2);
        if(!EqualRect(&now,&next))moves_.push_back({control,next});
    }
    // True when something moved, so that the window has to be painted.
    bool apply() {
        if(moves_.empty())return false;
        const auto place=[](const Move& move,auto set) {
            return set(move.control,move.to.left,move.to.top,move.to.right-move.to.left,move.to.bottom-move.to.top);
        };
        auto batch=BeginDeferWindowPos(static_cast<int>(moves_.size()));
        for(const auto& move:moves_){
            if(!batch)break; // A batch that failed is gone, with what was in it.
            batch=place(move,[&](HWND control,int x,int y,int w,int h) {
                return DeferWindowPos(batch,control,nullptr,x,y,w,h,flags);
            });
        }
        if(!batch||!EndDeferWindowPos(batch))
            for(const auto& move:moves_)place(move,[](HWND control,int x,int y,int w,int h) {
                return SetWindowPos(control,nullptr,x,y,w,h,flags);
            });
        moves_.clear();
        return true;
    }
private:
    // Copying old pixels while siblings move one by one picks up another control's image.
    static constexpr UINT flags=SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW;
    struct Move {HWND control;RECT to;};
    HWND parent_;
    std::vector<Move> moves_;
};

// The text of a STATIC or BUTTON that draws itself. Its own procedure would draw at once, outside WM_PAINT.
// WM_SETREDRAW stops that too, but takes WS_VISIBLE away for a moment.
inline LRESULT storeControlText(HWND control,const wchar_t* text) {
    const auto result=DefWindowProcW(control,WM_SETTEXT,0,reinterpret_cast<LPARAM>(text));
    InvalidateRect(control,nullptr,FALSE);
    return result;
}

// WM_ERASEBKGND of a list that draws its rows: they cover the rest, so only what lies below the last one is filled.
inline void eraseBelowRows(HWND list,HDC dc) {
    RECT rest{};
    GetClientRect(list,&rest);
    const auto rows=SendMessageW(list,LB_GETCOUNT,0,0);
    RECT last{};
    if(rows>0&&SendMessageW(list,LB_GETITEMRECT,static_cast<WPARAM>(rows-1),reinterpret_cast<LPARAM>(&last))!=LB_ERR)
        rest.top=std::max(rest.top,last.bottom);
    if(rest.top>=rest.bottom)return;
    const auto brush=reinterpret_cast<HBRUSH>(SendMessageW(GetParent(list),WM_CTLCOLORLISTBOX,
        reinterpret_cast<WPARAM>(dc),reinterpret_cast<LPARAM>(list)));
    if(brush)FillRect(dc,&rest,brush);
}

// What a plate of this height covers between two places of a list that is scrolled by `scroll`, in the window of the
// list. Empty when none of it is in sight.
inline RECT plateStrip(double before,double after,int high,int scroll,int margin,const RECT& client) {
    const RECT strip{client.left,static_cast<LONG>(std::lround(std::min(before,after)))-scroll-margin,client.right,
        static_cast<LONG>(std::lround(std::max(before,after)))-scroll+high+margin};
    RECT seen{};
    IntersectRect(&seen,&strip,&client);
    return seen;
}
}
