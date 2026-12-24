#pragma once

#include "core/common.h"

#include <deque>

namespace dx {

// A menu of Windows drawn in the colours of the app (App::measureMenuItem, App::drawMenuItem). Its keys, its place on
// the screen and what a screen reader hears of it stay those of Windows. The owner of the menu draws it, so
// every window that shows one passes WM_MEASUREITEM and WM_DRAWITEM to the app.
class SurfaceMenu {
public:
    struct Entry {
        enum class Kind {item,heading,rule} kind{Kind::item};
        std::wstring title;
        bool chosen{};
    };

    explicit SurfaceMenu(COLORREF color):background_(CreateSolidBrush(color)) {
        if(!handle_||!background_)return;
        MENUINFO style{sizeof(style)};
        style.fMask=MIM_BACKGROUND;style.hbrBack=background_;
        SetMenuInfo(handle_,&style);
    }
    ~SurfaceMenu(){if(handle_)DestroyMenu(handle_);if(background_)DeleteObject(background_);}
    SurfaceMenu(const SurfaceMenu&)=delete;
    SurfaceMenu& operator=(const SurfaceMenu&)=delete;
    explicit operator bool() const{return handle_!=nullptr;}
    HMENU get() const{return handle_;}

    void add(UINT id,std::wstring title,bool enabled=true) {
        insert(id,MFT_OWNERDRAW,enabled?MFS_ENABLED:MFS_GRAYED,{Entry::Kind::item,std::move(title)});
    }
    // One of several that exclude each other.
    void option(UINT id,std::wstring title,bool chosen) {
        insert(id,MFT_OWNERDRAW|MFT_RADIOCHECK,chosen?MFS_CHECKED:MFS_ENABLED,{Entry::Kind::item,std::move(title),chosen});
    }
    void heading(std::wstring title) {insert(0,MFT_OWNERDRAW,MFS_DISABLED,{Entry::Kind::heading,std::move(title)});}
    void rule() {insert(0,MFT_OWNERDRAW|MFT_SEPARATOR,MFS_DISABLED,{Entry::Kind::rule});}

private:
    void insert(UINT id,UINT type,UINT state,Entry entry) {
        if(!handle_)return;
        const auto at=static_cast<UINT>(entries_.size());
        auto& kept=entries_.emplace_back(std::move(entry));
        MENUITEMINFOW item{sizeof(item)};
        // The text is for screen readers and for the keys that jump to an item.
        item.fMask=MIIM_FTYPE|MIIM_STATE|MIIM_ID|MIIM_DATA|MIIM_STRING;
        item.fType=type;item.fState=state;item.wID=id;
        item.dwItemData=reinterpret_cast<ULONG_PTR>(&kept);item.dwTypeData=kept.title.data();
        InsertMenuItemW(handle_,at,TRUE,&item);
    }

    HMENU handle_{CreatePopupMenu()};
    HBRUSH background_{};
    std::deque<Entry> entries_; // Their addresses are given to Windows.
};
}
