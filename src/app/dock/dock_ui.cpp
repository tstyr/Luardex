#include "app/app.h"

namespace dx {
namespace {
constexpr int dockPreviewDelay=280;
constexpr int dockPreviewPollMs=45;

std::wstring dockAppName(const std::wstring& path) {
    ComPtr<IPropertyStore> properties;
    if(SUCCEEDED(SHGetPropertyStoreFromParsingName(path.c_str(),nullptr,GPS_DEFAULT,IID_PPV_ARGS(&properties)))){
        PROPVARIANT value{};
        std::wstring name;
        if(SUCCEEDED(properties->GetValue(PKEY_FileDescription,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)
            name=value.pwszVal;
        PropVariantClear(&value);
        if(!name.empty())return name;
    }
    return fs::path(path).stem().wstring();
}

double dockMagnification(int at,int hover) {
    return at==hover?1.0:0.0;
}
}

void App::refreshWindows() {
    tracker.refresh();
    std::vector<DockItem> next;
    auto add=[&](const std::wstring& exe,HWND hwnd) {
        if(exe.empty()) return;
        auto key=std::find_if(next.begin(),next.end(),[&](auto& item){return equal(item.exe,exe);});
        if(key==next.end()){
            next.push_back({exe,{},{}});
            key=std::prev(next.end());
        }
        if(hwnd&&std::find(key->windows.begin(),key->windows.end(),hwnd)==key->windows.end())
            key->windows.push_back(hwnd);
    };
    for(const auto& pin:cfg.pins)add(pin,nullptr);
    const auto pinnedCount=next.size();
    for(const auto& record:tracker.entries())add(record.path,record.hwnd);
    struct MinimizedContext { decltype(add)& insert; } context{add};
    EnumWindows([](HWND hwnd,LPARAM args)->BOOL {
        if(!IsWindowVisible(hwnd)||!IsIconic(hwnd)||GetWindow(hwnd,GW_OWNER)||
            (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return TRUE;
        DWORD pid{},cloaked{};GetWindowThreadProcessId(hwnd,&pid);
        DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
        if(pid!=GetCurrentProcessId()&&!cloaked){
            auto title=windowText(hwnd);
            if(!title.empty())reinterpret_cast<MinimizedContext*>(args)->insert(processPath(hwnd),hwnd);
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&context));
    // Keep surviving unpinned apps ahead of newly discovered apps, independent of window Z-order.
    auto insertion=next.begin()+pinnedCount;
    std::vector<std::wstring> kept;
    if(dockUi.order.empty())for(const auto& old:dockItems)kept.push_back(old.exe);
    else kept=std::exchange(dockUi.order,{}); // The order the user has just chosen.
    for(const auto& exe:kept){
        const auto found=std::find_if(insertion,next.end(),[&](const auto& item){return equal(item.exe,exe);});
        if(found!=next.end()){
            std::rotate(insertion,found,found+1);
            ++insertion;
        }
    }
    if(next.size()>14)next.resize(14);
    const bool sameSlots=dockChildren.size()==next.size()+1&&next.size()==dockItems.size()&&
        std::equal(next.begin(),next.end(),dockItems.begin(),[](const auto& a,const auto& b){return equal(a.exe,b.exe);});
    const auto foreground=GetForegroundWindow();
    if(sameSlots){
        for(size_t i=0;i<next.size();++i){
            const auto& old=dockItems[i];
            auto& item=next[i];
            item.name=old.name;
            const bool wasActive=std::find(old.windows.begin(),old.windows.end(),dockForeground)!=old.windows.end();
            const bool isActive=std::find(item.windows.begin(),item.windows.end(),foreground)!=item.windows.end();
            if(wasActive!=isActive||old.windows.empty()!=item.windows.empty())
                InvalidateRect(dockChildren[i+1],nullptr,FALSE);
        }
    }else{
        for(auto& item:next){
            const auto old=std::find_if(dockItems.begin(),dockItems.end(),[&](const auto& entry){return equal(entry.exe,item.exe);});
            item.name=old==dockItems.end()?dockAppName(item.exe):old->name;
        }
    }
    dockForeground=foreground;
    // The same apps in another order slide to their new places; any other change just rebuilds the Dock.
    std::vector<double> slide;
    if(!sameSlots&&dockUi.shown&&!full&&dockMotionEnabled()&&next.size()==dockItems.size()){
        std::vector<int> origin(next.size()+1,0);
        std::vector<double> drawn(dockItems.size()+1);
        for(size_t i=0;i<drawn.size();++i)drawn[i]=dockButtonSlot(i)-static_cast<double>(i);
        bool permutation=true;
        for(size_t i=0;i<next.size()&&permutation;++i){
            const auto old=std::find_if(dockItems.begin(),dockItems.end(),[&](const auto& entry){return equal(entry.exe,next[i].exe);});
            if(old==dockItems.end())permutation=false;
            else origin[i+1]=static_cast<int>(old-dockItems.begin())+1;
        }
        if(permutation)slide=dockSlideStart(origin,drawn);
    }
    dockItems=std::move(next);
    if(!sameSlots){
        dockUi.slide=std::move(slide);
        dockUi.slideStarted=dockUi.slide.empty()?0:ticks();
        if(dockUi.slideStarted)SetTimer(bar,dockTimer,10,nullptr);
        hoverDock(-1);
        dockUi.magnificationStarted=0;
        dockUi.magnification.clear();
        dockUi.magnificationFrom.clear();
        // A pressed button goes away with the others and gets no release, and its index may name another app.
        dockUi.dragItem=-1;
        if(std::exchange(dockUi.dragActive,false))dockUi.menuOpen=false;
        dockUi.dragVisual=false;dockUi.shift.clear();dockUi.lifted=-1;
        for (HWND hwnd:dockChildren)DestroyWindow(hwnd);
        dockChildren.clear();
        dockChildren.push_back(button(dock,L"アプリ一覧",dockId,0,0,0));
        for(size_t i=0;i<dockItems.size();++i){
            dockChildren.push_back(button(dock,dockItems[i].name.c_str(),dockId+1+static_cast<int>(i),0,0,0));
            icon(dockItems[i].exe);
        }
        layoutDock();
    }
    policy();
    refreshDockVisibility();
    if(!sameSlots)updateDockHover();
    else if((IsWindowVisible(preview)||IsWindowVisible(dockTip.window))&&previewSource!=dockPreviewSource())
        showDockPreview();
}
void App::layoutDock() {
    if(!dock)return;
    MONITORINFO displayInfo{sizeof(displayInfo)};
    GetMonitorInfoW(monitor,&displayInfo);
    const int bottom=dockBottomEdge(screen.rcMonitor,displayInfo.rcWork,shellHidden,
        dockRegistered?std::optional<LONG>(dockReserved.bottom):std::nullopt)-p(dockMargin);
    const int count=std::max(1,static_cast<int>(dockChildren.size()));
    const int slot=std::clamp((width(screen.rcMonitor)-p(42))/count,p(25),p(58));
    const int w=2*p(11)+slot*count,h=p(dockHeight),x=screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2;
    dockRect={x,bottom-h,x+w,bottom};
    SetWindowPos(dock,HWND_TOPMOST,x,bottom-h+static_cast<int>(std::lround(dockUi.offset)),w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    crop(dock,w,h,p(22));
    dockUi.slot=slot;
    placeDockButtons();
    syncSurface(dock);
    InvalidateRect(dock,nullptr,FALSE);
    layoutDockIndicator();
}
double App::dockSlideOffset(size_t button) const {
    if(!dockUi.slideStarted||button>=dockUi.slide.size())return 0.0;
    return dockUi.slide[button]*dockSlideRemaining(static_cast<double>(motionSince(dockUi.slideStarted)),ui::dockReorderDuration);
}
// Where a button is drawn, in slots from the first one: in its own slot, plus a running slide, or, while an
// app is dragged, the pointer's place for that app and the room made by the others.
double App::dockButtonSlot(size_t button) const {
    if(dockUi.dragActive&&dockUi.dragVisual){
        if(static_cast<int>(button)==dockUi.dragItem)return dockUi.dragPos;
        return static_cast<double>(button)+(button<dockUi.shift.size()?dockUi.shift[button]:0.0);
    }
    return static_cast<double>(button)+dockSlideOffset(button);
}
void App::placeDockButton(size_t button) {
    if(button>=dockChildren.size())return;
    const int slot=dockUi.slot,h=height(dockRect);
    const int x=p(11)+static_cast<int>(std::lround(dockButtonSlot(button)*slot));
    // The dragged app stays on top of the ones it passes.
    const bool lifted=dockUi.dragActive&&dockUi.dragVisual&&static_cast<int>(button)==dockUi.dragItem;
    SetWindowPos(dockChildren[button],lifted?HWND_TOP:nullptr,x,p(3),slot,h-p(7),SWP_NOACTIVATE|(lifted?0:SWP_NOZORDER));
}
void App::placeDockButtons() {
    for(size_t i=0;i<dockChildren.size();++i)placeDockButton(i);
    // What the raised button shows of its neighbours depends on where they are, so it paints again.
    if(dockUi.lifted>0&&static_cast<size_t>(dockUi.lifted)<dockChildren.size())
        InvalidateRect(dockChildren[dockUi.lifted],nullptr,FALSE);
}
// The last slot the dragged app may take: a pinned app can only be moved among the pinned ones.
int App::dockDragLimit() const {
    const int count=static_cast<int>(dockItems.size());
    const bool pinned=dockUi.dragItem>0&&dockUi.dragItem<=count&&dockPinned(dockItems[dockUi.dragItem-1].exe);
    return std::max(1,pinned?dockPinnedCount():count);
}
// The slot under the middle of the dragged app.
int App::dockDragInsertion() const {
    return std::clamp(static_cast<int>(std::lround(dockUi.dragPos)),1,dockDragLimit());
}
void App::beginDockDrag(HWND grabbed) {
    dockUi.dragVisual=dockMotionEnabled()&&!full&&dockUi.slot>0&&dockUi.dragItem>0&&
        static_cast<size_t>(dockUi.dragItem)<dockChildren.size();
    if(!dockUi.dragVisual)return;
    RECT bounds{};
    GetWindowRect(grabbed,&bounds);
    dockUi.dragGrab=dockUi.dragOrigin.x-bounds.left;
    // A slide that is still running goes on from where the buttons are drawn.
    dockUi.shift.assign(dockChildren.size(),0.0);
    for(size_t i=0;i<dockUi.shift.size();++i)dockUi.shift[i]=dockSlideOffset(i);
    dockUi.slide.clear();dockUi.slideStarted=0;
    dockUi.dragFrame=ticks();
    dockUi.lifted=dockUi.dragItem;
    SetTimer(bar,dockTimer,10,nullptr);
}
void App::moveDockDrag() {
    if(!dockUi.dragVisual||dockUi.dragItem<=0)return;
    POINT cursor{};
    GetCursorPos(&cursor);
    dockUi.dragPos=std::clamp(static_cast<double>(cursor.x-dockUi.dragGrab-dockRect.left-p(11))/std::max(1,dockUi.slot),
        1.0,static_cast<double>(dockDragLimit()));
    placeDockButton(static_cast<size_t>(dockUi.dragItem));
}
// Ends a drag and returns the slot the app was dropped in, or -1 outside the Dock. The buttons then slide on
// from where they are drawn, to their places or back.
int App::endDockDrag() {
    int insertion=-1;
    POINT cursor{};
    if(dockUi.dragActive&&GetCursorPos(&cursor)&&PtInRect(&dockRect,cursor)){
        const int count=static_cast<int>(dockItems.size());
        insertion=dockUi.dragVisual?dockDragInsertion():
            std::clamp(static_cast<int>((cursor.x-dockRect.left-p(11))/std::max(1,dockUi.slot)),0,count);
    }
    if(dockUi.dragVisual){
        bool moving=false;
        dockUi.slide.assign(dockChildren.size(),0.0);
        for(size_t i=0;i<dockUi.slide.size();++i){
            dockUi.slide[i]=dockButtonSlot(i)-static_cast<double>(i);
            moving=moving||std::abs(dockUi.slide[i])>1e-3;
        }
        dockUi.slideStarted=moving?ticks():0;
        if(!moving)dockUi.slide.clear();
        else SetTimer(bar,dockTimer,10,nullptr);
    }
    dockUi.dragActive=false;
    dockUi.dragVisual=false;
    dockUi.shift.clear();
    return insertion;
}
void App::layoutDockIndicator() {
    if(!dockIndicator)return;
    if(!cfg.dockIndicator||full||exiting||IsRectEmpty(&dockRect)){
        if(IsWindowVisible(dockIndicator))ShowWindow(dockIndicator,SW_HIDE);
        dockIndicatorBounds={};
        return;
    }
    const auto bounds=dockIndicatorRect(screen.rcMonitor,dockRect.bottom+p(8),p(72),p(4),p(2));
    if(EqualRect(&bounds,&dockIndicatorBounds)&&IsWindowVisible(dockIndicator))return;
    const int w=width(bounds),h=height(bounds);
    if(w!=width(dockIndicatorBounds)||h!=height(dockIndicatorBounds))crop(dockIndicator,w,h,h/2);
    if(SetWindowPos(dockIndicator,HWND_TOPMOST,bounds.left,bounds.top,w,h,
        SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_SHOWWINDOW))dockIndicatorBounds=bounds;
}
void App::refreshDockVisibility() {
    if(!dock||!bar)return;
    // With room reserved, maximized windows end above the Dock, so they do not collapse it.
    bool overlap=tracker.overlaps(dockRect,dynamicDockSpace());
    if(overlap!=dockUi.overlap)log(overlap?L"Dock overlap":L"Dock clear");
    dockUi.overlap=overlap;
    dockPresence=dockState({full,cfg.dockAlways,dockUi.overlap,dockUi.forced,dockUi.menuOpen||(tool&&toolType==Tool::apps)});
    const bool show=dockVisible(dockPresence);
    if(show!=dockUi.shown){
        dockUi.shown=show;
        if(show){
            if(!IsWindowVisible(dock)){
                // Moved before it is shown: the first time it still stands where it was laid out.
                dockUi.offset=dockHiddenOffset();
                SetWindowPos(dock,nullptr,dockRect.left,dockRect.top+static_cast<int>(std::lround(dockUi.offset)),0,0,
                    SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
            }
            ShowWindow(dock,SW_SHOWNOACTIVATE);
            layoutDock();
            // Painted below the edge, so that none of the movement passes during the painting.
            RedrawWindow(dock,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        } else hoverDock(-1);
        const double target=show?0.0:static_cast<double>(dockHiddenOffset());
        if(dockMotionEnabled()&&!full)startDockMove(target);
        else{dockUi.to=target;finishDockMove();}
        log(show?L"Dock shown":L"Dock hidden");
    }
    if(!full&&((dockUi.overlap&&!cfg.dockAlways)||panel!=Panel::closed))
        SetTimer(bar,edgeTimer,60,nullptr);
    else {KillTimer(bar,edgeTimer);dockUi.edgeSince=0;dockUi.forced=false;}
    updateDockSpace();
    layoutDockIndicator();
}
// Far enough down for the shadow to leave the screen too, so that hiding the window removes nothing visible.
int App::dockHiddenOffset() const { return p(dockHeight)+p(dockMargin)+p(dockFringe); }
void App::startDockMove(double to) {
    dockUi.from=dockUi.offset;dockUi.to=to;
    dockUi.moveStarted=std::chrono::steady_clock::now();
    scheduleFrame();
    if(!frameArmed)finishDockMove();
}
void App::animateDockMove() {
    if(!dockUi.moveStarted)return;
    const std::chrono::duration<double,std::milli> age=std::chrono::steady_clock::now()-*dockUi.moveStarted;
    // Rising takes the show duration, sinking the dismiss one. The debug replay sinks a shown Dock.
    const double progress=age.count()*motionSpeed/(dockUi.to<dockUi.from?ui::dockDuration:ui::dockDismissDuration);
    if(progress>=1.){finishDockMove();return;}
    dockUi.offset=std::lerp(dockUi.from,dockUi.to,ui::ease(progress));
    placeDock();
}
void App::finishDockMove() {
    dockUi.moveStarted.reset();
    dockUi.offset=dockUi.to;
    if(dockUi.shown)placeDock();
    else{ShowWindow(dock,SW_HIDE);dockSurface.hide();}
}
// Moves the Dock and the material behind it to the current offset. Neither changes otherwise, so nothing is drawn.
void App::placeDock() {
    RECT bounds=dockRect;
    OffsetRect(&bounds,0,static_cast<int>(std::lround(dockUi.offset)));
    SetWindowPos(dock,nullptr,bounds.left,bounds.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    if(dockGlass&&!dockSurface.present(bounds,255))syncSurface(dock);
}
LONG App::dockEdge() const {
    return dockBottomEdge(screen.rcMonitor,screen.rcWork,shellHidden,
        dockRegistered?std::optional<LONG>(dockReserved.bottom):std::nullopt);
}
// Changes the reservation only once the Dock has settled: never per animation frame, during a window drag
// or while a full-screen app is in front.
void App::updateDockSpace() {
    if(!bar||exiting)return;
    if(!dynamicDockSpace()){
        dockSpace.reset();KillTimer(bar,dockSpaceTimer);
        if(dockRegistered){unreserveDock();layoutDock();}
        return;
    }
    const auto wanted=dockSpaceWanted(dockPresence);
    if(!wanted){dockSpace.reset();KillTimer(bar,dockSpaceTimer);return;}
    // Either button, so that swapped mouse buttons count as a drag too.
    const bool busy=dockUi.moveStarted.has_value()||((GetAsyncKeyState(VK_LBUTTON)|GetAsyncKeyState(VK_RBUTTON))&0x8000)!=0;
    if(dockSpace.update(*wanted,dockRegistered,busy,ticks())){
        if(*wanted)reserveDock();else unreserveDock();
        layoutDock();
    }
    if(dockSpace.pending())SetTimer(bar,dockSpaceTimer,120,nullptr);
    else KillTimer(bar,dockSpaceTimer);
}
void App::applyDockSpace() {
    dockSpaceFailed=false;
    refreshDockVisibility();
}
namespace {
class DockMenu {
    HMENU handle_{CreatePopupMenu()};
    HBRUSH background_{};
    std::deque<std::wstring> labels_;
public:
    explicit DockMenu(COLORREF color):background_(CreateSolidBrush(color)) {
        if(!handle_||!background_)return;
        MENUINFO style{sizeof(style)};
        style.fMask=MIM_BACKGROUND;style.hbrBack=background_;
        SetMenuInfo(handle_,&style);
    }
    ~DockMenu(){if(handle_)DestroyMenu(handle_);if(background_)DeleteObject(background_);}
    DockMenu(const DockMenu&)=delete;
    DockMenu& operator=(const DockMenu&)=delete;
    HMENU get() const{return handle_;}
    void add(UINT id,std::wstring title) {
        if(!handle_)return;
        const auto at=static_cast<UINT>(labels_.size());
        auto& value=labels_.emplace_back(std::move(title));
        MENUITEMINFOW item{sizeof(item)};
        item.fMask=MIIM_FTYPE|MIIM_ID|MIIM_DATA|MIIM_STRING;
        item.fType=MFT_OWNERDRAW;item.wID=id;
        item.dwItemData=reinterpret_cast<ULONG_PTR>(value.c_str());item.dwTypeData=value.data();
        InsertMenuItemW(handle_,at,TRUE,&item);
    }
};
}
void App::selectDock(int at) {
    closePreview();
    if(at==0){
        if(tool&&toolType==Tool::apps&&!toolClosing)closeTool();
        else showTool(Tool::apps);
        return;
    }
    if(tool&&toolType==Tool::apps)closeTool();
    if(--at<0||static_cast<size_t>(at)>=dockItems.size())return;
    auto item=dockItems[at];
    if(item.windows.empty()){launchTarget(item.exe);return;}
    if(item.windows.size()==1){activate(item.windows.front());return;}
    DockMenu menu(palette().card);
    for(size_t i=0;i<item.windows.size();++i)
        menu.add(static_cast<UINT>(1+i),windowText(item.windows[i]));
    POINT point{};GetCursorPos(&point);
    hoverDock(-1);
    dockUi.menuOpen=true;SetForegroundWindow(dock);
    const int choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    PostMessageW(dock,WM_NULL,0,0);
    dockUi.menuOpen=false;
    if(choice>0&&static_cast<size_t>(choice)<=item.windows.size())activate(item.windows[choice-1]);
    refreshDockVisibility();
}
void App::contextDock(int at) {
    closePreview();
    if(at==0){showTool(Tool::settings);return;}
    if(tool&&toolType==Tool::apps)closeTool();
    if(--at<0||static_cast<size_t>(at)>=dockItems.size())return;
    auto item=dockItems[at];
    auto pin=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](auto& value){return equal(value,item.exe);});
    DockMenu menu(palette().card);
    menu.add(1,pin==cfg.pins.end()?L"Dock にピン留め":L"ピン留めを外す");
    menu.add(2,L"アプリを起動");
    if(item.windows.size()==1)menu.add(3,L"ウィンドウを閉じる");
    if(pin!=cfg.pins.end()){menu.add(4,L"左へ移動");menu.add(5,L"右へ移動");}
    POINT point{};GetCursorPos(&point);
    dockUi.menuOpen=true;SetForegroundWindow(dock);
    const UINT choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    dockUi.menuOpen=false;
    if(choice==1){
        if(pin!=cfg.pins.end())cfg.pins.erase(pin);
        else if(cfg.pins.size()<24)cfg.pins.push_back(item.exe);
    }
    if(choice==2)launchTarget(item.exe);
    if(choice==3&&IsWindow(item.windows.front()))PostMessageW(item.windows.front(),WM_CLOSE,0,0);
    if(choice==4&&pin!=cfg.pins.end()&&pin!=cfg.pins.begin())std::iter_swap(pin,pin-1);
    if(choice==5&&pin!=cfg.pins.end()&&pin+1!=cfg.pins.end())std::iter_swap(pin,pin+1);
    if(choice){dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);refreshWindows();}
}
void App::closePreview() {
    dockUi.previewDue=0;
    if(bar)KillTimer(bar,dockPreviewTimer);
    hideTip(dockTip);
    if(previewImage&&IsWindowVisible(previewImage))ShowWindow(previewImage,SW_HIDE);
    if(preview&&IsWindowVisible(preview))ShowWindow(preview,SW_HIDE);
    if(thumbnail){DwmUnregisterThumbnail(thumbnail);thumbnail=nullptr;}
    previewSource=nullptr;
}
bool App::overDockPreview(POINT point) const {
    if (!previewSource || !IsWindowVisible(preview)) return false;
    const auto slot = dockUi.hovered;
    if (slot < 0 || static_cast<size_t>(slot) >= dockChildren.size()) return false;
    RECT bounds{}, anchor{};
    return GetWindowRect(preview, &bounds) && GetWindowRect(dockChildren[slot], &anchor) &&
        dockPreviewContains(bounds, anchor.top, point);
}

void App::closeDockPreviewWindow() {
    const auto target = previewSource;
    if (!IsWindowVisible(preview) || !target || dockPreviewSource() != target) return;
    hoverDock(-1);
    if (!PostMessageW(target, WM_CLOSE, 0, 0)) log(L"Could not close the Dock preview window");
}

HWND App::dockPreviewSource() const {
    if(dockUi.hovered<=0||static_cast<size_t>(dockUi.hovered)>dockItems.size())return nullptr;
    const auto& windows=dockItems[dockUi.hovered-1].windows;
    const auto canPreview=[](HWND hwnd){return IsWindowVisible(hwnd)&&!IsIconic(hwnd);};
    if(previewSource&&std::find(windows.begin(),windows.end(),previewSource)!=windows.end()&&canPreview(previewSource))
        return previewSource;
    const auto found=std::find_if(windows.begin(),windows.end(),canPreview);
    return found==windows.end()?nullptr:*found;
}
void App::showDockPreview() {
    if(dockUi.hovered<0||static_cast<size_t>(dockUi.hovered)>=dockChildren.size()||!dockUi.shown||dockUi.menuOpen||GetCapture())return;
    RECT anchor{};
    if(!GetWindowRect(dockChildren[dockUi.hovered],&anchor))return;
    const auto source=dockPreviewSource();
    closePreview();
    if(source&&!preview)preview=window(previewClass,L"Dock プレビュー",WS_POPUP,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
    if(preview&&!previewImage){
        previewImage=window(previewClass,L"Dock キャプチャ",WS_POPUP,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
        if(previewImage)SetWindowLongPtrW(previewImage,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(preview));
    }
    if (preview && !previewClose)
        previewClose = button(preview, L"プレビューのウィンドウを閉じる", previewCloseId, 0, 0, ui::dockPreviewClose, ui::dockPreviewClose);
    previewSource=source;
    dockTip.lines[0]=windowText(dockChildren[dockUi.hovered]);
    const int availableWidth=width(screen.rcMonitor)-2*p(9);
    const int inset = p(ui::dockPreviewInset), header = p(ui::dockPreviewHeader), gap = p(13);
    const int outerRadius = p(cardCorner()), innerRadius = std::max(0, outerRadius - inset);
    const int centerX = anchor.left + width(anchor) / 2;
    const SIZE imageLimit{std::min(p(250), availableWidth - 2 * inset),
        std::min<LONG>(p(166), anchor.top - screen.rcMonitor.top - gap - header - inset)};
    std::optional<DockPreviewLayout> layout;
    if (source && previewImage && SUCCEEDED(DwmRegisterThumbnail(previewImage, source, &thumbnail))) {
        SIZE natural{};
        if (SUCCEEDED(DwmQueryThumbnailSourceSize(thumbnail, &natural)))
            layout = dockPreviewLayout(natural, imageLimit, std::min(p(126), availableWidth), inset, header);
        if (layout) {
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY;
            props.fVisible = TRUE;
            props.opacity = 255;
            props.rcDestination = {0, 0, width(layout->image), height(layout->image)};
            if (FAILED(DwmUpdateThumbnailProperties(thumbnail, &props))) layout.reset();
        }
        if (!layout) {
            DwmUnregisterThumbnail(thumbnail);
            thumbnail = nullptr;
        }
    }
    if (!layout) {
        placeTip(dockTip, centerX, anchor.top - p(tooltipHeight) - gap, availableWidth);
        return;
    }
    const auto& capture = layout->image;
    const int w = layout->card.cx, h = layout->card.cy;
    const int x=std::clamp(centerX-w/2,static_cast<int>(screen.rcMonitor.left)+p(9),
        static_cast<int>(screen.rcMonitor.right)-w-p(9));
    const int y = anchor.top - h - gap;
    const int iw=width(capture),ih=height(capture);
    crop(preview,w,h,outerRadius);
    if (previewClose) {
        const int margin = inset, size = p(ui::dockPreviewClose);
        SetWindowPos(previewClose, nullptr, w - margin - size, margin, size, size,
            SWP_NOACTIVATE | SWP_NOZORDER);
    }
    SetWindowPos(preview,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    crop(previewImage,iw,ih,std::min(innerRadius,std::min(iw,ih)/2));
    SetWindowPos(previewImage,HWND_TOPMOST,x+capture.left,y+capture.top,iw,ih,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    InvalidateRect(preview,nullptr,FALSE);
    SetTimer(bar,dockPreviewTimer,dockPreviewPollMs,nullptr);
}
void App::drawDock(HDC dc,RECT rect) {
    fill(dc,rect,dockGlass?paintKey:palette().base);
    if(!dockGlass)rounded(dc,rect,p(24),palette().line,true);
}
bool App::dockMotionEnabled() const {
    BOOL animation=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animation,0);
    return animation&&!cfg.reduceMotion;
}
void App::updateDockHover() {
    int at=-1;
    POINT point{};
    if(!exiting&&dockUi.shown&&!dockUi.menuOpen&&GetCursorPos(&point)){
        const auto hit=WindowFromPoint(point);
        if(hit&&(hit==dock||GetParent(hit)==dock||dockSurface.isInputWindow(hit))){
            // Not ChildWindowFromPointEx: the see-through part of an item counts as outside the Dock there.
            if(const auto child=childAt(dock,point)){
                const int slot=GetDlgCtrlID(child)-dockId;
                if(slot>=0&&static_cast<size_t>(slot)<dockChildren.size()&&dockChildren[slot]==child)
                    at=slot;
            }
        }
    }
    if (at < 0 && (overDockPreview(point) || (previewClose && GetCapture() == previewClose))) return;
    hoverDock(at);
}
void App::hoverDock(int at) {
    if(at==dockUi.hovered)return;
    closePreview();
    const auto old=dockUi.hovered;
    dockUi.hovered=at;
    if(old>=0)InvalidateRect(dockChildren[old],nullptr,FALSE);
    if(at>=0){
        InvalidateRect(dockChildren[at],nullptr,FALSE);
        dockUi.previewDue=ticks()+dockPreviewDelay;
        SetTimer(bar,dockPreviewTimer,dockPreviewDelay,nullptr);
    }
    if(dockUi.magnification.size()!=dockChildren.size())dockUi.magnification.assign(dockChildren.size(),0);
    if(full||!dockMotionEnabled()){
        dockUi.magnificationStarted=0;
        for(size_t i=0;i<dockUi.magnification.size();++i){
            const auto target=dockMagnification(static_cast<int>(i),at);
            if(dockUi.magnification[i]==target)continue;
            dockUi.magnification[i]=target;
            InvalidateRect(dockChildren[i],nullptr,FALSE);
        }
        return;
    }
    if(at>=0){
        // A new hover keeps only its own icon enlarged during the transition.
        for(size_t i=0;i<dockUi.magnification.size();++i){
            if(i==static_cast<size_t>(at)||dockUi.magnification[i]==0)continue;
            dockUi.magnification[i]=0;
            InvalidateRect(dockChildren[i],nullptr,FALSE);
        }
    }
    dockUi.magnificationFrom=dockUi.magnification;
    dockUi.magnificationStarted=ticks();
    SetTimer(bar,dockTimer,10,nullptr);
}
void App::animateDock() {
    const FrameScope probe{*this};
    const auto now=ticks();
    if(dockUi.magnificationStarted){
        const auto age=motionSince(dockUi.magnificationStarted);
        const auto blend=ui::ease(static_cast<double>(age)/ui::hoverDuration);
        for(size_t i=0;i<dockUi.magnification.size()&&i<dockChildren.size();++i){
            const double ending=dockMagnification(static_cast<int>(i),dockUi.hovered);
            const auto value=dockUi.magnificationFrom[i]+(ending-dockUi.magnificationFrom[i])*blend;
            if(std::abs(value-dockUi.magnification[i])>.009||(age>=ui::hoverDuration&&value!=dockUi.magnification[i])){
                dockUi.magnification[i]=value;InvalidateRect(dockChildren[i],nullptr,FALSE);
            }
        }
        if(age>=ui::hoverDuration)dockUi.magnificationStarted=0;
    }
    if(dockUi.dragActive&&dockUi.dragVisual){
        // The buttons in between ease aside, whatever the frame rate.
        const double blend=1.0-std::exp(-static_cast<double>(now-dockUi.dragFrame)*motionSpeed/ui::dockMakeWayMs);
        dockUi.dragFrame=now;
        const int insertion=dockDragInsertion();
        for(size_t i=1;i<dockUi.shift.size();++i){
            const double target=dockMakeWay(static_cast<int>(i),dockUi.dragItem,insertion);
            dockUi.shift[i]=std::abs(target-dockUi.shift[i])<.002?target:dockUi.shift[i]+(target-dockUi.shift[i])*blend;
        }
        placeDockButtons();
    }else if(dockUi.slideStarted){
        if(motionSince(dockUi.slideStarted)>=static_cast<ULONGLONG>(ui::dockReorderDuration)){
            // Placed once more without the offsets, so that the buttons end exactly on their slots.
            dockUi.slideStarted=0;dockUi.slide.clear();
        }
        placeDockButtons();
    }
    if(!dockUi.magnificationStarted&&!dockUi.slideStarted&&!(dockUi.dragActive&&dockUi.dragVisual))
        KillTimer(bar,dockTimer);
}
bool App::dockPinned(const std::wstring& exe) const {
    return std::any_of(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,exe);});
}
// Pinned apps come first, so they are the leading run of items.
int App::dockPinnedCount() const {
    int count=0;
    while(static_cast<size_t>(count)<dockItems.size()&&dockPinned(dockItems[count].exe))++count;
    return count;
}
void App::reorderDock(int from,int to) {
    if(from<=0||to<=0||from==to||static_cast<size_t>(std::max(from,to))>dockItems.size())return;
    const auto source=dockItems[from-1].exe,destination=dockItems[to-1].exe;
    if(!dockPinned(source)&&!dockPinned(destination)){
        // Apps that are not pinned keep their order while they run, so this needs no saving.
        std::vector<std::wstring> order;
        for(const auto& item:dockItems)order.push_back(item.exe);
        const auto moved=order[from-1];
        order.erase(order.begin()+(from-1));
        order.insert(order.begin()+(to-1),moved);
        dockUi.order=std::move(order);
        refreshWindows();
        return;
    }
    auto pinned=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,source);});
    if(pinned!=cfg.pins.end())cfg.pins.erase(pinned);
    if(cfg.pins.size()>=24)return;
    auto insert=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,destination);});
    if(insert!=cfg.pins.end()&&from<to)++insert;
    cfg.pins.insert(insert,source);
    dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);refreshWindows();
}

// The raised button covers parts of its neighbours. Every button paints on one keyed surface, so the key
// colour it fills with would cut holes in them: it draws the covered parts again, and then itself.
void App::paintDockBeneath(const ButtonPaint& paint) {
    const auto at=paint.id-dockId;
    RECT own{};
    if(at<0||static_cast<size_t>(at)>=dockChildren.size()||!GetWindowRect(dockChildren[at],&own))return;
    for(size_t other=0;other<dockChildren.size();++other){
        RECT area{},shared{};
        if(static_cast<int>(other)==at||!GetWindowRect(dockChildren[other],&area)||!IntersectRect(&shared,&own,&area))continue;
        const int saved=SaveDC(paint.dc);
        IntersectClipRect(paint.dc,shared.left-own.left,shared.top-own.top,shared.right-own.left,shared.bottom-own.top);
        SetViewportOrgEx(paint.dc,area.left-own.left,area.top-own.top,nullptr);
        auto beneath=paint;
        beneath.rect={0,0,width(area),height(area)};
        beneath.id=dockId+static_cast<int>(other);
        beneath.hover=false;
        drawDockButton(beneath);
        RestoreDC(paint.dc,saved);
    }
}

void App::drawDockButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto isHover=paint.hover;
    const auto at=id-dockId;
    if(at>0&&at==dockUi.lifted)paintDockBeneath(paint);
    const auto scale=at>=0&&static_cast<size_t>(at)<dockUi.magnification.size()?dockUi.magnification[at]:0.0;
    const int size=std::clamp(p(ui::dockIcon)+static_cast<int>(std::lround(p(ui::dockIconHover-ui::dockIcon)*scale)),p(14),std::max(p(14),width(r)-p(3)));
    const int mid=width(r)/2,bottom=height(r)-p(2);
    if(at==0){
        const int box=std::min(p(38),width(r)-p(3));
        const int centerY=height(r)/2-p(3);
        ui::card(dc,symbolAt(mid-box/2,centerY-box/2,box),p(11),isHover?c.hover:c.card,c.line);
        const int glyph=std::min(p(20),box);
        ui::icon(dc,Glyph::grid,symbolAt(mid-glyph/2,centerY-glyph/2,glyph),c.accent);
    }else if(at>0&&static_cast<size_t>(at)<=dockItems.size()){
        const auto& app=dockItems[at-1];
        const auto iconArea=symbolAt((width(r)-size)/2,(height(r)-size)/2-p(3),size);
        if(!dockImages.draw(dc,iconArea,app.exe)){
            if(auto appIcon=icon(app.exe))DrawIconEx(dc,iconArea.left,iconArea.top,appIcon,size,size,0,nullptr,DI_NORMAL);
            else paint.centered(Glyph::apps,p(21),c.quiet);
        }
        const bool running=!app.windows.empty();
        const bool front=std::find(app.windows.begin(),app.windows.end(),dockForeground)!=app.windows.end();
        if(running)ui::card(dc,{mid-p(front?6:2),bottom-p(4),mid+p(front?6:2),bottom},p(2),front?c.accent:c.quiet);
    }
}
} // namespace dx
