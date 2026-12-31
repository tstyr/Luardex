#include "app/app.h"

namespace dx {
HWND App::moduleButton(int module) const {
    if(module==trayModule)return trayButtons.back().button;
    return module>0&&static_cast<size_t>(module)<=barItems.size()?barItems[module-1].button:nullptr;
}

void App::createTrayButtons() {
    for(int slot=0;slot<=trayIconSlots;++slot){
        auto& item=trayButtons[slot];
        item.button=button(bar,slot==trayIconSlots?L"常駐アプリ":L"",trayButtonBase+slot,0,0,0);
        if(!item.button)continue;
        SetPropW(item.button,ui::surfaceHoverControl,reinterpret_cast<HANDLE>(1));
        if(slot<trayIconSlots)SetPropW(item.button,ui::immediateSurfaceClick,reinterpret_cast<HANDLE>(1));
    }
}

void App::hoverTray(HWND control) {
    if(control&&((!trayStarted&&!isLiveButton(control))||GetParent(control)!=bar||!GetPropW(control,ui::surfaceHoverControl)))control=nullptr;
    if(trayHoverTarget==control)return;
    trayHoverTarget=control;
    KillTimer(bar,trayHoverTimer);
    hideTip(trayTip);
    if(control)SetTimer(bar,trayHoverTimer,420,nullptr);
}

void App::showTrayTip() {
    const bool live=isLiveButton(trayHoverTarget);
    if(!trayHoverTarget||(!trayStarted&&!live)||!IsWindowVisible(trayHoverTarget))return;
    POINT cursor{};
    RECT bounds{};
    GetCursorPos(&cursor);
    if(!GetWindowRect(trayHoverTarget,&bounds)||!PtInRect(&bounds,cursor))return;
    const auto top=WindowFromPoint(cursor);
    if(!barSurface.isInputWindow(top)&&top!=trayHoverTarget)return;
    if(live)trayTip.lines=liveTip(GetDlgCtrlID(trayHoverTarget)-liveButtonBase);
    else{
        const int slot=GetDlgCtrlID(trayHoverTarget)-trayButtonBase;
        const auto* item=slot>=0&&slot<trayIconSlots?trayItem(traySlots[slot]):nullptr;
        trayTip.lines={item?(item->help.empty()?item->name:item->help):L"常駐アプリ",L""};
    }
    placeTip(trayTip,bounds.left+width(bounds)/2,bounds.bottom+p(5),p(290));
}

void App::syncTrayApps() {
    const bool enable=cfg.showTrayApps&&!safe;
    if(enable==trayStarted)return;
    trayStarted=enable;
    if(enable)trayApps.start(bar,trayAppsReady);
    else{
        if(requestedPanel==Panel::tray)setPanel(Panel::closed);
        hoverTray(nullptr);
        trayApps.stop();
        traySnapshot.reset();
    }
}

const TrayItem* App::trayItem(int index) const {
    return traySnapshot&&index>=0&&static_cast<size_t>(index)<traySnapshot->items.size()?
        &traySnapshot->items[index]:nullptr;
}

int App::measureTrayButtons(int total,int maximum) {
    for(auto& button:trayButtons)button.size=0;
    const auto old=traySlots;
    traySlots.fill(-1);
    if(trayStarted&&total+p(38)<=maximum){
        const int count=traySnapshot?static_cast<int>(traySnapshot->items.size()):0;
        int slot=0;
        for(int index=0;index<count&&slot<trayIconSlots&&total+p(32)+p(38)<=maximum;++index){
            // Hidden icons stay in the list, as Windows keeps them off its taskbar too.
            if(!traySnapshot->items[index].icon||traySnapshot->items[index].hidden)continue;
            auto& button=trayButtons[slot];
            button.pos=total-p(barSpacing());
            button.size=p(32);
            total+=button.size;
            traySlots[slot++]=index;
        }
        auto& expand=trayButtons.back();
        expand.pos=total-p(barSpacing());
        expand.size=p(38);
        total+=expand.size;
    }
    if(old!=traySlots)hoverTray(nullptr);
    for(int slot=0;slot<trayIconSlots;++slot){
        const auto* item=trayItem(traySlots[slot]);
        const auto handle=trayButtons[slot].button;
        const auto* caption=item?item->name.c_str():L"";
        if(handle&&windowText(handle)!=caption)SetWindowTextW(handle,caption);
    }
    return total;
}

void App::updateTrayApps() {
    const auto changed=trayApps.snapshot();
    if(traySnapshot==changed)return;
    // A pressed control must not acquire another item's action while an Explorer update is applied.
    if(const auto capture=GetCapture()){
        const auto target=barSurface.isInputWindow(capture)?barSurface.pressedControl():
            dropdownSurface.isInputWindow(capture)?dropdownSurface.pressedControl():capture;
        const int id=GetDlgCtrlID(target);
        if((GetParent(target)==bar&&id>=trayButtonBase&&id<trayButtonBase+trayIconSlots)||
            (panel==Panel::tray&&GetParent(target)==dropdown&&id>=detail+trayRowFirst&&id<detail+trayRowFirst+trayRows)){
            SendMessageW(capture,WM_CANCELMODE,0,0);
            if(GetCapture()==capture)ReleaseCapture();
        }
    }
    traySnapshot=changed;
    const auto hovered=trayHoverTarget;
    hoverTray(nullptr);
    measureBar();
    if(hovered){
        POINT cursor{};
        GetCursorPos(&cursor);
        if(childAt(bar,cursor)==hovered)hoverTray(hovered);
    }
    for(const auto& item:trayButtons)if(item.button)InvalidateRect(item.button,nullptr,FALSE);
    if(panel==Panel::tray)layoutDropdown();
}

namespace {
// The overflow list, a menu, or a shell flyout such as notifications, quick settings, Start or search.
bool trayFlyout(HWND window) {
    if(!window)return false;
    wchar_t name[96]{};
    GetClassNameW(window,name,static_cast<int>(std::size(name)));
    const std::wstring_view type{name};
    if(type==L"#32768"||type==L"NotifyIconOverflowWindow"||type==L"TopLevelWindowForOverflowXamlIsland")return true;
    const auto path=processPath(window);
    const auto file=std::wstring_view(path).substr(path.find_last_of(L'\\')+1);
    return equal(file,L"ShellExperienceHost.exe")||equal(file,L"ShellHost.exe")||
        equal(file,L"StartMenuExperienceHost.exe")||equal(file,L"SearchHost.exe");
}
// Whether the standard taskbar is still being used. The taskbar keeping the focus does not count, or a
// click on its empty space would keep it for good.
bool taskbarInUse() {
    POINT cursor{};
    if(!GetCursorPos(&cursor))return true;
    for(const auto name:{L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd"})
        for(HWND tray=nullptr;(tray=FindWindowExW(nullptr,tray,name,nullptr))!=nullptr;){
            RECT bounds{};
            if(GetWindowRect(tray,&bounds)&&PtInRect(&bounds,cursor))return true;
        }
    if(const HWND under=WindowFromPoint(cursor);under&&trayFlyout(GetAncestor(under,GA_ROOT)))return true;
    GUITHREADINFO thread{sizeof(thread)};
    if(GetGUIThreadInfo(0,&thread)&&(thread.flags&(GUI_INMENUMODE|GUI_POPUPMENUMODE|GUI_SYSTEMMENUMODE)))return true;
    return trayFlyout(GetForegroundWindow());
}
}

void App::showSystemTray() {
    setPanel(Panel::closed);
    // Only a taskbar that this app hid is hidden again, so one that was visible anyway stays.
    const bool hideAgain=hideAfterPeek(shellHidden,temporaryTray,trayRestore.hideAfter)||trayPeek.active()||peekAfterRestore;
    if(shellHidden||trayRestore.hideAfter||!taskbarVisible())taskbar(false,true);
    else trayApps.refresh();
    if(hideAgain&&trayRestore.pending)peekAfterRestore=true;
    else if(hideAgain){trayPeek.start(ticks());SetTimer(bar,trayPeekTimer,400,nullptr);}
}

void App::updateTrayPeek() {
    if(!trayPeek.active()||exiting){KillTimer(bar,trayPeekTimer);return;}
    // Full-screen apps and a locked session are left alone until they are gone.
    if(!trayPeek.update(full||taskbarInUse(),ticks()))return;
    KillTimer(bar,trayPeekTimer);
    taskbar(true);
}

void App::activateTrayItem(const TrayItem& item) {
    // A hidden icon is opened from the standard list of hidden icons, on the taskbar shown for it.
    if(item.hidden){showSystemTray();trayApps.openHiddenIcons();return;}
    if(!item.invokable){showSystemTray();return;}
    trayApps.invoke(item);
    setPanel(Panel::closed);
}

void App::trayBarCommand(int slot) {
    if(!trayStarted||full)return;
    hoverTray(nullptr);
    if(slot==trayIconSlots){
        RECT bounds{};
        if(GetWindowRect(bar,&bounds)&&screen.rcWork.bottom-bounds.bottom<p(107)){showSystemTray();return;}
        setPanel(requestedPanel==Panel::tray?Panel::closed:Panel::tray);
        return;
    }
    if(slot>=0&&slot<trayIconSlots)
        if(const auto* item=trayItem(traySlots[slot]))activateTrayItem(*item);
}

void App::trayPanelCommand(int id,int event) {
    if(event!=BN_CLICKED||requestedPanel!=Panel::tray||!trayStarted)return;
    if(id==trayNative){showSystemTray();return;}
    if(id==trayPrev||id==trayNext){
        trayPage+=id==trayPrev?-1:1;
        layoutDropdown();
        return;
    }
    if(id>=trayRowFirst&&id<trayRowFirst+trayPageRows)
        if(const auto* item=trayItem(trayPage*trayPageRows+id-trayRowFirst))activateTrayItem(*item);
}

bool App::trayContextMenu(HWND parent,HWND child,LPARAM position) {
    if(!trayStarted||!child||GetParent(child)!=parent)return false;
    const int id=GetDlgCtrlID(child);
    const bool trayBar=parent==bar&&id>=trayButtonBase&&id<=trayButtonBase+trayIconSlots;
    const bool trayRow=parent==dropdown&&panel==Panel::tray&&id>=detail+trayRowFirst&&id<detail+trayRowFirst+trayRows;
    if(!trayBar&&!trayRow)return false;
    const auto menu=CreatePopupMenu();
    if(!menu)return true;
    AppendMenuW(menu,MF_STRING,1,L"Windows の通知領域を表示");
    POINT point{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
    if(position==-1){
        RECT bounds{};
        GetWindowRect(child,&bounds);
        point={bounds.left,bounds.bottom};
    }
    SetForegroundWindow(parent);
    const auto command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,0,parent,nullptr);
    DestroyMenu(menu);
    if(command==1)showSystemTray();
    return true;
}

void App::layoutTrayPanel(int w,int h) {
    const int count=traySnapshot?static_cast<int>(traySnapshot->items.size()):0;
    trayPageRows=std::clamp((h-p(96))/std::max(1,p(34)),0,trayRows);
    const int lastPage=count&&trayPageRows?(count-1)/trayPageRows:0;
    trayPage=std::clamp(trayPage,0,lastPage);
    const auto place=[&](int id,int x,int y,int width,int height,bool visible){
        const auto control=GetDlgItem(dropdown,detail+id);
        if(!control)return;
        if(!visible){ShowWindow(control,SW_HIDE);return;}
        SetWindowPos(control,nullptr,x,y,width,height,SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
    };
    for(int row=0;row<trayRows;++row){
        const auto* item=row<trayPageRows?trayItem(trayPage*trayPageRows+row):nullptr;
        const auto control=GetDlgItem(dropdown,detail+trayRowFirst+row);
        if(item&&control&&windowText(control)!=item->name)SetWindowTextW(control,item->name.c_str());
        place(trayRowFirst+row,p(12),p(46)+row*p(34),std::max(1,w-p(24)),p(32),item);
        if(item&&control)InvalidateRect(control,nullptr,FALSE);
    }
    EnableWindow(GetDlgItem(dropdown,detail+trayPrev),trayPage>0);
    EnableWindow(GetDlgItem(dropdown,detail+trayNext),trayPage<lastPage);
    place(trayPrev,w-p(84),p(12),p(32),p(32),lastPage>0);
    place(trayNext,w-p(50),p(12),p(32),p(32),lastPage>0);
    const auto native=GetDlgItem(dropdown,detail+trayNative);
    place(trayNative,p(12),h-p(42),std::min(std::max(1,w-p(24)),native?panelLinkWidth(windowText(native)):0),p(32),h>=p(70));
}

void App::drawTrayPanel(HDC dc,RECT area) {
    const auto color=palette();
    const int count=traySnapshot?static_cast<int>(traySnapshot->items.size()):0;
    const int pages=trayPageRows?std::max(1,(count+trayPageRows-1)/trayPageRows):1;
    drawPanelTitle(dc,L"常駐アプリ",area.right-p(pages>1?146:ui::panelInset));
    if(pages>1){
        const auto page=std::to_wstring(trayPage+1)+L" / "+std::to_wstring(pages);
        ui::label(dc,page,{area.right-p(145),p(12),area.right-p(90),p(43)},smallFont,color.quiet,
            DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    }
    if(!count){
        const auto message=!traySnapshot?L"通知領域を確認しています":
            traySnapshot->available?L"取得できる常駐アプリがありません":L"Windows の通知領域を表示して確認してください";
        surfaceText(dc,message,{p(20),p(45),area.right-p(20),p(81)},smallFont,color.quiet);
    }
}

bool App::drawTrayButton(const DRAWITEMSTRUCT& item,HWND parent,COLORREF background,bool focused,bool pressed,bool hover) {
    const int id=static_cast<int>(item.CtlID);
    const bool onBar=parent==bar&&id>=trayButtonBase&&id<=trayButtonBase+trayIconSlots;
    const bool onPanel=parent==dropdown&&panel==Panel::tray&&id>=detail+trayRowFirst&&id<=detail+trayNext;
    if(!onBar&&!onPanel)return false;

    const auto color=palette();
    const RECT r=item.rcItem;
    const auto dc=item.hDC;
    ui::fill(dc,r,background);
    RECT box=r;
    InflateRect(&box,-p(2),-p(onBar?4:1));
    const bool expanded=onBar&&id==trayButtonBase+trayIconSlots&&selectedModule==trayModule;
    const auto fill=expanded?ui::mix(color.raised,color.accent,.10):pressed||hover?color.hover:CLR_INVALID;
    if(expanded||focused||pressed||hover)
        ui::card(dc,box,p(onBar?ui::groupRadius:ui::rowRadius),fill,expanded||focused?color.focus:CLR_INVALID);
    const bool onGlass=onBar?barGlass:dropdownGlass;
    const bool directlyOnGlass=onGlass&&fill==CLR_INVALID;
    const auto backdrop=directlyOnGlass?materialFor().tone:fill!=CLR_INVALID?fill:color.base;
    const TrayIconColors iconColors{color.text,backdrop,directlyOnGlass};
    const int middle=height(r)/2;
    if(onBar){
        const int slot=id-trayButtonBase;
        if(slot==trayIconSlots){
            const int x=width(r)/2;
            const int d=p(3);
            const auto ink=expanded?color.accent:color.quiet;
            for(int offset:{-6,0,6})ui::card(dc,symbolAt(x+p(offset)-d/2,middle-d/2,d),d,ink);
        }else if(const auto* entry=trayItem(traySlots[slot]);entry&&entry->icon){
            const int size=p(18);
            entry->icon->draw(dc,symbolAt((width(r)-size)/2,(height(r)-size)/2,size),iconColors);
        }
        return true;
    }
    const int panelId=id-detail;
    const bool enabled=(item.itemState&ODS_DISABLED)==0;
    if(panelId==trayPrev||panelId==trayNext){
        ui::label(dc,panelId==trayPrev?L"‹":L"›",r,heading,enabled?color.text:color.quiet,
            DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    }else if(panelId==trayNative){
        drawPanelLink(dc,box,windowText(item.hwndItem),pressed||hover,focused);
    }else if(const auto* entry=trayItem(trayPage*trayPageRows+panelId-trayRowFirst)){
        const int size=p(18);
        if(entry->icon)entry->icon->draw(dc,symbolAt(p(ui::rowInset),middle-size/2,size),iconColors);
        const int mark=entry->hidden?p(52):0;
        surfaceText(dc,entry->name,{p(entry->icon?38:ui::rowInset),0,r.right-p(ui::rowInset)-mark,r.bottom},font,color.text);
        if(mark)ui::label(dc,L"非表示",{r.right-p(ui::rowInset)-mark,0,r.right-p(ui::rowInset),r.bottom},smallFont,color.quiet,
            DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
    }
    return true;
}
} // namespace dx
