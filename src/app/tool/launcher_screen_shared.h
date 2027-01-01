#pragma once
// What several of the launcher_screen files need: the pauses of its timers and the tooltips of its tiles.
#include "core/common.h"
#include <commctrl.h>
#include <unordered_set>

namespace dx {
inline constexpr UINT launcherRestDelay=6000; // Milliseconds after closing until the icons of the pages are packed.
// Between two rounds of painting tiles ahead, in milliseconds. A page is ready about a third of a second
// after the launcher has opened; a longer pause left the first turn waiting for its tiles.
inline constexpr int screenWarmPause=16;

// Tracks full-screen tile tooltip registrations so first-open skips 35 synchronous TTM_ADDTOOLW calls
// while hover and idle warm ticks register each HWND at most once and unregister cleanly on destroy.
struct ScreenTileTooltips {
    HWND tooltip{};
    HWND viewport{};
    std::unordered_set<HWND> registered;
    size_t nextSlot{};
    bool settled{};

    void sync(HWND nextTooltip,HWND nextViewport) {
        if(tooltip==nextTooltip&&viewport==nextViewport)return;
        reset(nextTooltip,nextViewport);
    }
    void reset(HWND nextTooltip=nullptr,HWND nextViewport=nullptr) {
        registered.clear();
        tooltip=nextTooltip;
        viewport=nextViewport;
        nextSlot=0;
        settled=false;
    }
    void noteGrown() { settled=false; }
    bool has(HWND tile) const { return registered.contains(tile); }
    bool pending(size_t buttonCount) const {
        return tooltip&&viewport&&!settled&&nextSlot<buttonCount;
    }
    bool registerTile(HWND targetTooltip,HWND targetViewport,HWND tile) {
        if(!targetTooltip||!targetViewport||!tile)return false;
        sync(targetTooltip,targetViewport);
        if(registered.contains(tile))return true;
        if(!IsWindow(targetTooltip)||!IsWindow(tile)||GetParent(tile)!=targetViewport)return false;
        TTTOOLINFOW tip{sizeof(tip)};
        tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
        tip.hwnd=targetViewport;
        tip.uId=reinterpret_cast<UINT_PTR>(tile);
        tip.lpszText=LPSTR_TEXTCALLBACKW;
        if(!SendMessageW(targetTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip)))return false;
        registered.insert(tile);
        return true;
    }
    void clearAndUnregister(HWND targetTooltip,HWND targetViewport) {
        if(targetTooltip&&targetViewport&&targetTooltip==tooltip&&targetViewport==viewport&&
            IsWindow(targetTooltip)&&IsWindow(targetViewport)){
            for(const auto tile:registered){
                if(!IsWindow(tile)||GetParent(tile)!=targetViewport)continue;
                TTTOOLINFOW tip{sizeof(tip)};
                tip.uFlags=TTF_IDISHWND;
                tip.hwnd=targetViewport;
                tip.uId=reinterpret_cast<UINT_PTR>(tile);
                SendMessageW(targetTooltip,TTM_DELTOOLW,0,reinterpret_cast<LPARAM>(&tip));
            }
        }
        reset();
    }
};
inline ScreenTileTooltips screenTileTooltips;
}
