// The apps in the Dock, its layout, and what a click on one does. The rest is beside it, in the other files of dock_*.cpp.
#include "app/app.h"
#include "app/display_area.h"
#include "app/dock/dock_pins.h"
#include "app/dock/dock_shared.h"
#include "app/saved_apps.h"
#include <memory>
#include <type_traits>

namespace dx {
void App::refreshWindows() {
    tracker.refresh();
    checkDeskCover(); // A widget behind a maximized or full-screen window is not asked for.
    std::vector<std::pair<std::wstring,HWND>> running;
    for(const auto& record:tracker.entries())
        if(!record.path.empty())running.emplace_back(record.path,record.hwnd);
    struct MinimizedContext { std::vector<std::pair<std::wstring,HWND>>& list; } context{running};
    EnumWindows([](HWND hwnd,LPARAM args)->BOOL {
        if(!IsWindowVisible(hwnd)||!IsIconic(hwnd)||GetWindow(hwnd,GW_OWNER)||
            (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return TRUE;
        DWORD pid{},cloaked{};GetWindowThreadProcessId(hwnd,&pid);
        DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
        if(pid!=GetCurrentProcessId()&&!cloaked){
            auto title=windowText(hwnd);
            if(!title.empty()){
                auto path=processPath(hwnd);
                if(!path.empty())reinterpret_cast<MinimizedContext*>(args)->list.emplace_back(std::move(path),hwnd);
            }
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&context));
    std::vector<std::wstring> runningPaths;
    for(const auto& [path,hwnd]:running)
        if(std::none_of(runningPaths.begin(),runningPaths.end(),[&](const auto& known){return equal(known,path);}))
            runningPaths.push_back(path);
    auto migrations=reconcileVersionedPins(cfg.pins,runningPaths,[](const std::wstring& path){
        return !isLocalFixedPath(path)||GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES;
    });
    if(dockItems.empty()){
        for(size_t i=0;i<cfg.pins.size();++i){
            const auto resolved=resolveMissingVersionedPin(cfg.pins[i]);
            if(resolved.empty())continue;
            if(std::any_of(cfg.pins.begin(),cfg.pins.end(),[&](const auto& entry){return equal(entry,resolved);}))continue;
            migrations.push_back({i,cfg.pins[i],resolved});
            cfg.pins[i]=resolved;
        }
    }
    if(!migrations.empty()){
        for(const auto& move:migrations){
            dockImages.migrate(move.from,move.to);
            for(auto& watch:dockIconWatches){
                if(equal(watch.exe,move.from)){
                    watch.exe=move.to;
                    watch.known=false;
                    watch.pendingReload=false;
                    watch.pendingFresh=false;
                    watch.retryAt=0;
                    watch.attempts=0;
                }
            }
        }
        settingsChanged();
    }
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
    for(const auto& [path,hwnd]:running)add(path,hwnd);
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
    std::vector<std::pair<std::wstring,bool>> toReload;
    if(sameSlots){
        for(size_t i=0;i<next.size();++i){
            const auto& old=dockItems[i];
            auto& item=next[i];
            item.name=old.name;
            if(old.windows.empty()&&!item.windows.empty()){
                const auto stamp=readLocalFileStamp(item.exe);
                bool fileChanged=false;
                auto watch=std::find_if(dockIconWatches.begin(),dockIconWatches.end(),
                    [&](const auto& entry){return equal(entry.exe,item.exe);});
                if(watch==dockIconWatches.end()){
                    dockIconWatches.push_back({item.exe});
                    watch=std::prev(dockIconWatches.end());
                }
                if(stamp.valid){
                    if(watch->known){
                        fileChanged=(!watch->exists&&stamp.exists)||
                            (watch->exists&&stamp.exists&&(watch->writeTime!=stamp.writeTime||watch->fileSize!=stamp.fileSize));
                    }
                    watch->known=true;
                    watch->exists=stamp.exists;
                    watch->writeTime=stamp.writeTime;
                    watch->fileSize=stamp.fileSize;
                }
                if(fileChanged){
                    const auto name=dockAppName(item.exe);
                    if(!name.empty()&&name!=item.name){
                        item.name=name;
                        SetWindowTextW(dockChildren[i+1],item.name.c_str());
                    }
                }
                if(fileChanged||dockImages.needsLoad(item.exe)){
                    watch->attempts=0;
                    watch->retryAt=0;
                    toReload.emplace_back(item.exe,fileChanged);
                }
            }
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
        }
        {
            std::lock_guard lock(index.mutex);
            dockImages.sync(dockItems,index.images,[](size_t){});
            dockImages.prioritize(index.pending,dockItems);
        }
        index.work.notify_all();
        layoutDock();
    }
    syncDockWatches();
    for(const auto& [exe,fresh]:toReload)requestDockIconReload(exe,fresh);
    if(!sameSlots){
        for(const auto& move:migrations)
            if(dockImages.needsLoad(move.to))requestDockIconReload(move.to,false);
    }
    policy();
    refreshDockVisibility();
    if(!sameSlots)updateDockHover();
    else if((IsWindowVisible(preview)||IsWindowVisible(dockTip.window))&&previewWindows!=dockPreviewWindows())
        showDockPreview();
}

void App::layoutDock() {
    if(!dock)return;
    // The Shell may still be changing the work area. Position the Dock and poll its edge from the
    // same last good reading, even when the monitor handle has just become invalid.
    MONITORINFO displayInfo{sizeof(displayInfo)};
    if(GetMonitorInfoW(monitor,&displayInfo))updateWorkArea(screen,displayInfo);
    const int bottom=dockEdge()-p(dockMargin);
    const int count=std::max(1,static_cast<int>(dockChildren.size()));
    const int slot=std::clamp((width(screen.rcMonitor)-p(42))/count,p(25),p(58));
    const int w=2*p(11)+slot*count,h=p(dockHeight),x=screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2;
    dockRect={x,bottom-h,x+w,bottom};
    SetWindowPos(dock,HWND_TOPMOST,x,bottom-h+static_cast<int>(std::lround(dockUi.offset)),w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    crop(dock,w,h,p(ui::dockRadius));
    dockUi.slot=slot;
    placeDockButtons();
    syncSurface(dock);
    InvalidateRect(dock,nullptr,FALSE);
    layoutDockIndicator();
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
    SurfaceMenu menu(palette().card);
    for(size_t i=0;i<item.windows.size();++i)
        menu.add(static_cast<UINT>(1+i),windowText(item.windows[i]));
    POINT point{};GetCursorPos(&point);
    hoverDock(-1);
    dockUi.menuOpen=true;SetForegroundWindow(dock);
    const int choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    PostMessageW(dock,WM_NULL,0,0);
    dockUi.menuOpen=false;
    if(exiting)return;
    if(choice>0&&static_cast<size_t>(choice)<=item.windows.size()&&matchesDockWindow(item.windows[choice-1],item.exe))
        activate(item.windows[choice-1]);
    refreshDockVisibility();
}
void App::contextDock(int at) {
    closePreview();
    if(at==0){showTool(Tool::settings);return;}
    if(tool&&toolType==Tool::apps)closeTool();
    if(--at<0||static_cast<size_t>(at)>=dockItems.size())return;
    auto item=dockItems[at];
    const bool pinned=dockPinned(item.exe);
    SurfaceMenu menu(palette().card);
    menu.add(1,pinned?L"ピン留めを外す":L"Dock にピン留め",pinned||cfg.pins.size()<24);
    menu.add(2,L"アプリを起動");
    DWORD owner{};
    if(item.windows.size()==1&&GetWindowThreadProcessId(item.windows.front(),&owner))menu.add(3,L"ウィンドウを閉じる");
    if(pinned){menu.add(4,L"左へ移動");menu.add(5,L"右へ移動");}
    POINT point{};GetCursorPos(&point);
    dockUi.menuOpen=true;SetForegroundWindow(dock);
    const UINT choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    dockUi.menuOpen=false;
    if(exiting||!choice)return;
    bool changed=false;
    if(choice==1)changed=changeSavedApp(cfg.pins,item.exe,24,pinned?SavedAppChange::remove:SavedAppChange::add);
    if(choice==2)launchTarget(item.exe);
    if(choice==3&&owner&&item.windows.size()==1){
        const auto target=item.windows.front();
        DWORD current{};
        if(GetWindowThreadProcessId(target,&current)&&current==owner&&matchesDockWindow(target,item.exe)&&
            !PostMessageW(target,WM_CLOSE,0,0))log(L"Could not close the Dock window");
    }
    if(pinned&&(choice==4||choice==5))
        changed=changeSavedApp(cfg.pins,item.exe,24,choice==4?SavedAppChange::earlier:SavedAppChange::later);
    if(changed)settingsChanged();
    refreshWindows();
}
} // namespace dx
