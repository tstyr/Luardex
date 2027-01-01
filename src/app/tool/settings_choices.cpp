#include "app/app.h"
#include "app/tool/settings_choices.h"
#include "app/tool/settings_pane.h"
#include "app/tool/settings_paint.h"
// The list of choices that opens over a page of the settings.

namespace dx {
namespace {
constexpr UINT_PTR choiceRevealTimer=1;
constexpr int choiceRevealMs=ui::segmentSlideMs;
constexpr int choiceRowHeight=30;
constexpr int choicePadding=5;
}

void App::openSettingChoices(int id,std::vector<SettingOption> options,int selected) {
    if(toolType!=Tool::settings||!settingsBody.window||options.empty())return;
    const auto anchor=GetDlgItem(settingsBody.window,setting+id);
    if(!anchor||!GetPropW(anchor,settingChoice))return;
    if(anchor==settingsChoicePopup.anchor){closeSettingChoices(true);return;}
    closeSettingChoices();

    auto& popup=settingsChoicePopup;
    // A sibling of the viewport keeps its rows from painting over the open list.
    popup.window=child(tool,L"STATIC",L"",0,0,0,1,1,WS_CLIPCHILDREN|WS_CLIPSIBLINGS,false);
    const auto context=reinterpret_cast<DWORD_PTR>(this);
    if(!popup.window||!SetWindowSubclass(popup.window,settingsChoiceFrame,0,context)){
        log(L"Could not create settings choice frame");
        closeSettingChoices();
        return;
    }
    popup.anchor=anchor;
    popup.options=std::move(options);
    popup.selected=selected;
    popup.list=child(popup.window,L"LISTBOX",uiText(L"選択肢").c_str(),0,0,0,1,1,
        LBS_HASSTRINGS|LBS_OWNERDRAWFIXED|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_TABSTOP);
    if(!popup.list||!SetWindowSubclass(popup.list,settingsChoiceList,0,context)){
        log(L"Could not create settings choice list");
        closeSettingChoices();
        return;
    }
    themeSettingsList(popup.list);
    SendMessageW(popup.list,LB_SETITEMHEIGHT,0,p(choiceRowHeight));
    for(const auto& option:popup.options){
        if(SendMessageW(popup.list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(option.label.c_str()))<0){
            log(L"Could not add a settings choice");
            closeSettingChoices();
            return;
        }
    }
    if(animationsEnabled()&&SetTimer(popup.window,choiceRevealTimer,std::max(8u,1000u/std::max(60u,displayHz)),nullptr))
        popup.started=ticks();
    layoutSettingChoices();
    if(!popup.list)return;
    // Selected once the list has its size, so that a long list scrolls the row into view.
    SendMessageW(popup.list,LB_SETCURSEL,selected,0);
    SetFocus(popup.list);
    InvalidateRect(anchor,nullptr,FALSE);
}

void App::closeSettingChoices(bool restoreFocus) {
    auto& popup=settingsChoicePopup;
    if(!popup.window)return;
    const auto anchor=popup.anchor,window=popup.window;
    popup={};
    DestroyWindow(window);
    if(!anchor||!IsWindow(anchor))return;
    InvalidateRect(anchor,nullptr,FALSE);
    if(restoreFocus){
        RECT bounds{},viewport{};
        GetWindowRect(anchor,&bounds);GetClientRect(settingsBody.window,&viewport);
        MapWindowPoints(HWND_DESKTOP,settingsBody.window,reinterpret_cast<POINT*>(&bounds),2);
        if(bounds.top>=p(3)&&bounds.bottom<=viewport.bottom-p(3))SetFocus(anchor);
        else SetFocus(settingsBody.window);
    }
}

void App::layoutSettingChoices() {
    auto& popup=settingsChoicePopup;
    if(!popup.window||!popup.list)return;
    RECT pane{},bounds{};
    GetClientRect(settingsBody.window,&pane);
    GetWindowRect(popup.anchor,&bounds);
    MapWindowPoints(HWND_DESKTOP,settingsBody.window,reinterpret_cast<POINT*>(&bounds),2);
    const int margin=p(3),padding=p(choicePadding);
    const ui::SettingsCell viewport{margin,margin,width(pane)-p(settingsScrollRail)-2*margin,height(pane)-2*margin};
    const ui::SettingsCell anchor{bounds.left,bounds.top,width(bounds),height(bounds)};
    const bool opening=popup.placement.offset.height==0;
    if(opening){
        popup.placement=ui::placeSettingChoices(viewport,anchor,static_cast<int>(popup.options.size()),
            p(choiceRowHeight),padding,p(4));
        if(!popup.placement.offset.height||popup.placement.offset.width<=2*padding){closeSettingChoices();return;}
    }
    const auto box=popup.placement.boundsAt(anchor);
    RECT clip{viewport.x-box.x,viewport.y-box.y,
        viewport.x+viewport.width-box.x,viewport.y+viewport.height-box.y};
    const RECT contents{0,0,box.width,box.height};
    IntersectRect(&clip,&clip,&contents);
    POINT origin{box.x,box.y};
    MapWindowPoints(settingsBody.window,tool,&origin,1);
    RECT previous{};
    GetWindowRect(popup.window,&previous);
    MapWindowPoints(HWND_DESKTOP,tool,reinterpret_cast<POINT*>(&previous),2);
    const RECT next{origin.x,origin.y,origin.x+box.width,origin.y+box.height};
    if(!EqualRect(&previous,&next))
        SetWindowPos(popup.window,HWND_TOP,origin.x,origin.y,box.width,box.height,SWP_NOACTIVATE|SWP_NOCOPYBITS);
    if(opening)SetWindowPos(popup.list,nullptr,padding,padding,box.width-2*padding,box.height-2*padding,
        SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);
    if(opening||!EqualRect(&clip,&popup.viewportClip)){
        popup.viewportClip=clip;
        revealSettingChoices();
    }
    if(!IsWindowVisible(popup.window))ShowWindow(popup.window,SW_SHOWNOACTIVATE);
}

void App::revealSettingChoices() {
    auto& popup=settingsChoicePopup;
    RECT client{};
    GetClientRect(popup.window,&client);
    const int w=width(client),h=height(client);
    const auto elapsed=popup.started?motionSince(popup.started):choiceRevealMs;
    if(elapsed>=choiceRevealMs&&popup.started){
        KillTimer(popup.window,choiceRevealTimer);
        popup.started=0;
    }
    if(const auto outline=ui::SurfaceShape{w,h,p(ui::groupRadius)}.region()){
        auto clip=popup.viewportClip;
        if(popup.started){
            const auto visible=std::max(1,static_cast<int>(std::lround(h*ui::segmentPosition(0,1,elapsed))));
            const bool above=popup.placement.above;
            const RECT band{0,above?h-visible:0,w,above?h:visible};
            IntersectRect(&clip,&clip,&band);
        }
        // Keep the list open and focused even while it is outside the viewport.
        if(const auto visible=CreateRectRgnIndirect(&clip)){
            CombineRgn(outline,outline,visible,RGN_AND);
            DeleteObject(visible);
        }
        if(!SetWindowRgn(popup.window,outline,TRUE))DeleteObject(outline);
    }
}

bool App::handleSettingsInput(const MSG& msg) {
    if(!tool||toolType!=Tool::settings)return false;
    auto& popup=settingsChoicePopup;
    if(msg.message==WM_MOUSEWHEEL&&(msg.hwnd==tool||IsChild(tool,msg.hwnd))){
        // Native wheel messages can target the focused child in a different viewport.
        const auto under=WindowFromPoint({GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)});
        if(!under)return false;
        HWND target=under;
        if(under==popup.window||under==popup.list){
            RECT listArea{};
            GetClientRect(popup.list,&listArea);
            if(under!=popup.list||height(listArea)>=static_cast<int>(popup.options.size())*p(choiceRowHeight))
                target=settingsBody.window;
        }else if(under!=settingsBody.window&&!IsChild(settingsBody.window,under)&&
                 under!=settingsNav.window&&!IsChild(settingsNav.window,under)){
            return false;
        }
        SendMessageW(target,msg.message,msg.wParam,msg.lParam);
        return true;
    }
    if(!popup.window)return false;
    if(msg.message==WM_KEYDOWN&&msg.hwnd==popup.list){
        if(msg.wParam==VK_ESCAPE){closeSettingChoices(true);return true;}
        if(msg.wParam==VK_RETURN||msg.wParam==VK_SPACE){
            if(!(msg.lParam&(1LL<<30)))selectSettingChoice(static_cast<int>(SendMessageW(popup.list,LB_GETCURSEL,0,0)));
            return true;
        }
        if(msg.wParam==VK_TAB){
            const auto next=GetNextDlgTabItem(tool,popup.anchor,(GetKeyState(VK_SHIFT)&0x8000)!=0);
            closeSettingChoices();
            if(next){SetFocus(next);ensureSettingVisible(next);}
            return true;
        }
    }
    if(msg.message==WM_LBUTTONDOWN||msg.message==WM_RBUTTONDOWN){
        if(msg.hwnd!=popup.anchor&&msg.hwnd!=popup.window&&!IsChild(popup.window,msg.hwnd)){
            if(msg.hwnd==settingsBody.window||msg.hwnd==settingsNav.window){
                const auto& pane=msg.hwnd==settingsBody.window?settingsBody:settingsNav;
                const auto rail=settingsScrollTrack(pane);
                if(PtInRect(&rail,{GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)}))return false;
            }
            closeSettingChoices();
        }
    }
    return false;
}

LRESULT CALLBACK App::settingsChoiceFrame(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& popup=app.settingsChoicePopup;
    const auto c=app.palette();
    // It lies on a card, from which it has to stand out.
    const auto face=app.highContrast()||app.lightTheme()?c.card:ui::mix(c.card,c.text,.05);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(hwnd,&ps);
        RECT rect{};GetClientRect(hwnd,&rect);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            ui::fill(out,rect,face);
            ui::card(out,rect,app.p(ui::groupRadius),face,app.highContrast()?c.line:ui::mix(face,c.text,.12));
        });
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_TIMER:
        if(w==choiceRevealTimer&&popup.window==hwnd){app.revealSettingChoices();return 0;}
        break;
    case WM_CTLCOLORLISTBOX:
        SetBkColor(reinterpret_cast<HDC>(w),face);SetDCBrushColor(reinterpret_cast<HDC>(w),face);
        SetTextColor(reinterpret_cast<HDC>(w),c.text);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    case WM_DRAWITEM:{
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if(item.hwndItem!=popup.list||item.itemID>=popup.options.size())break;
        bufferedPaint(item.hDC,item.rcItem,[&](HDC out){
            const int index=static_cast<int>(item.itemID);
            const bool checked=index==popup.selected;
            const bool active=(item.itemState&ODS_SELECTED)!=0;
            auto row=item.rcItem;
            ui::fill(out,row,face);
            InflateRect(&row,0,-app.p(1));
            if(checked||active||index==popup.hovered){
                const auto fill=checked?ui::mix(c.hover,c.accent,.14):c.hover;
                ui::card(out,row,app.p(ui::innerRadius(ui::groupRadius,choicePadding)),fill,active&&(item.itemState&ODS_FOCUS)?c.focus:CLR_INVALID);
            }
            const int size=app.p(13);
            // The load row is an action, so it reads like one instead of like a face.
            const bool action=popup.options[index].value==loadFontsOption&&
                GetDlgCtrlID(popup.anchor)-setting==appearanceFontChoice;
            if(checked||action)ui::icon(out,action?Glyph::chevron:Glyph::check,
                symbolAt(row.right-app.p(20),row.top+(height(row)-size)/2,size),action?c.quiet:c.accent);
            surfaceText(out,popup.options[index].label,
                {row.left+app.p(7),row.top,row.right-app.p(23),row.bottom},app.smallFont,action?c.accent:c.text);
        });
        return TRUE;
    }
    case WM_NCDESTROY:
        if(popup.window==hwnd)popup={};
        RemoveWindowSubclass(hwnd,settingsChoiceFrame,key);
        break;
    }
    return DefSubclassProc(hwnd,msg,w,l);
}

LRESULT CALLBACK App::settingsChoiceList(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& popup=app.settingsChoicePopup;
    if(msg==WM_ERASEBKGND){eraseBelowRows(hwnd,reinterpret_cast<HDC>(w));return 1;}
    if(msg==WM_MOUSEMOVE||msg==WM_MOUSELEAVE){
        const auto item=msg==WM_MOUSEMOVE?SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l):MAKELRESULT(0,1);
        const int hovered=HIWORD(item)?-1:LOWORD(item);
        if(popup.hovered!=hovered){
            if(popup.hovered<0&&hovered>=0){
                TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
                TrackMouseEvent(&track);
            }
            popup.hovered=hovered;
            InvalidateRect(hwnd,nullptr,FALSE);
        }
    }
    if(msg==WM_LBUTTONUP&&GetCapture()==hwnd){
        const auto item=SendMessageW(hwnd,LB_ITEMFROMPOINT,0,l);
        const auto result=DefSubclassProc(hwnd,msg,w,l);
        if(!HIWORD(item)&&popup.list==hwnd)app.selectSettingChoice(LOWORD(item));
        return result;
    }
    if(msg==WM_KILLFOCUS&&popup.list==hwnd&&reinterpret_cast<HWND>(w)!=popup.anchor){
        const auto result=DefSubclassProc(hwnd,msg,w,l);
        app.closeSettingChoices();
        return result;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,settingsChoiceList,key);
    return DefSubclassProc(hwnd,msg,w,l);
}
} // namespace dx
