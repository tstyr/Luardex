#include "app/app.h"
#include "app/display_area.h"
#include "app/dock/dock_pins.h"
#include "app/saved_apps.h"
#include <appmodel.h>
#include <memory>
#include <type_traits>

namespace dx {
namespace {
constexpr int dockPreviewDelay=280;
constexpr int dockPreviewPollMs=45;

// A menu can outlive one of its windows. A recycled HWND alone is not enough to act on another app.
bool matchesDockWindow(HWND window,const std::wstring& exe) {
    return IsWindowVisible(window)&&equal(processPath(window),exe);
}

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

bool isLocalFixedPath(std::wstring_view path) {
    if(path.size()<3||path[1]!=L':'||(path[2]!=L'\\'&&path[2]!=L'/'))return false;
    const wchar_t root[4]{path[0],L':',L'\\',L'\0'};
    return GetDriveTypeW(root)==DRIVE_FIXED;
}

struct FileStamp {
    bool valid{}, exists{};
    ULONGLONG writeTime{}, fileSize{};
};

FileStamp readLocalFileStamp(const std::wstring& path) {
    if(!isLocalFixedPath(path))return {};
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if(!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&data)){
        const auto error=GetLastError();
        if(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND)return {true,false,0,0};
        return {};
    }
    const ULONGLONG write=(static_cast<ULONGLONG>(data.ftLastWriteTime.dwHighDateTime)<<32)|data.ftLastWriteTime.dwLowDateTime;
    const ULONGLONG size=(static_cast<ULONGLONG>(data.nFileSizeHigh)<<32)|data.nFileSizeLow;
    return {true,true,write,size};
}

std::wstring resolveMissingVersionedPin(const std::wstring& pin) {
    if(!isLocalFixedPath(pin)||GetFileAttributesW(pin.c_str())!=INVALID_FILE_ATTRIBUTES)return {};
    const auto oldError=GetLastError();
    const bool definitelyGone=oldError==ERROR_FILE_NOT_FOUND||oldError==ERROR_PATH_NOT_FOUND;
    if(const auto msix=parseMsixPath(pin)){
        const auto family=msix->familyName();
        UINT32 count{},bufferLength{};
        const auto probe=GetPackagesByPackageFamily(family.c_str(),&count,nullptr,&bufferLength,nullptr);
        if((probe!=ERROR_INSUFFICIENT_BUFFER&&probe!=ERROR_SUCCESS)||!count||!bufferLength)return {};
        std::vector<PWSTR> names(count);
        std::vector<wchar_t> buffer(bufferLength);
        if(GetPackagesByPackageFamily(family.c_str(),&count,names.data(),&bufferLength,buffer.data())!=ERROR_SUCCESS)
            return {};
        std::wstring best,bestVersion;
        for(UINT32 i=0;i<count;++i){
            UINT32 pathLength{};
            const auto lenStatus=GetPackagePathByFullName(names[i],&pathLength,nullptr);
            if(lenStatus!=ERROR_INSUFFICIENT_BUFFER||!pathLength)continue;
            std::wstring pkgPath(pathLength,L'\0');
            if(GetPackagePathByFullName(names[i],&pathLength,pkgPath.data())!=ERROR_SUCCESS)continue;
            if(!pkgPath.empty()&&pkgPath.back()==L'\0')pkgPath.pop_back();
            const auto candidate=(fs::path(pkgPath)/msix->subpath).wstring();
            const auto match=matchUpdatedPin(pin,candidate);
            if(match==PinMatch::none||(match!=PinMatch::newerVersion&&!definitelyGone))continue;
            if(GetFileAttributesW(candidate.c_str())==INVALID_FILE_ATTRIBUTES)continue;
            const auto candMsix=parseMsixPath(candidate);
            if(!candMsix)continue;
            if(best.empty()||compareDotVersion(candMsix->version,bestVersion)>0){
                best=candidate;
                bestVersion=candMsix->version;
            }
        }
        return best;
    }
    if(const auto vp=parseVersionedPath(pin)){
        if(!isLocalFixedPath(vp->parent))return {};
        std::error_code error;
        fs::directory_iterator it(vp->parent,fs::directory_options::skip_permission_denied,error),end;
        std::wstring best,bestVersion;
        bool bestNumeric{};
        ULONGLONG bestTime{};
        int scanned=0;
        for(;!error&&it!=end&&scanned<256;it.increment(error),++scanned){
            std::error_code dirError;
            if(!it->is_directory(dirError)||dirError)continue;
            const auto candidate=(it->path()/vp->subpath).wstring();
            const auto match=matchUpdatedPin(pin,candidate);
            if(match==PinMatch::none||(match!=PinMatch::newerVersion&&!definitelyGone))continue;
            if(!fs::is_regular_file(candidate,dirError)||dirError)continue;
            const auto candVp=parseVersionedPath(candidate);
            if(!candVp)continue;
            const auto stamp=readLocalFileStamp(candidate);
            const auto writeTime=stamp.valid&&stamp.exists?stamp.writeTime:0ULL;
            bool better=best.empty();
            if(!better){
                if(candVp->numeric&&bestNumeric){
                    const int cmp=compareDotVersion(candVp->version,bestVersion);
                    better=cmp>0||(cmp==0&&writeTime>bestTime);
                }else{
                    better=writeTime>bestTime;
                }
            }
            if(better){
                best=candidate;
                bestVersion=candVp->version;
                bestNumeric=candVp->numeric;
                bestTime=writeTime;
            }
        }
        return best;
    }
    return {};
}
}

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

void App::syncDockWatches() {
    std::erase_if(dockIconWatches,[&](const auto& watch){
        return std::none_of(dockItems.begin(),dockItems.end(),[&](const auto& item){return equal(item.exe,watch.exe);});
    });
    for(const auto& item:dockItems){
        const auto existing=std::find_if(dockIconWatches.begin(),dockIconWatches.end(),
            [&](const auto& watch){return equal(watch.exe,item.exe);});
        if(existing!=dockIconWatches.end())continue;
        DockIconWatch watch{item.exe};
        const auto stamp=readLocalFileStamp(item.exe);
        if(stamp.valid){
            watch.known=true;
            watch.exists=stamp.exists;
            watch.writeTime=stamp.writeTime;
            watch.fileSize=stamp.fileSize;
        }
        dockIconWatches.push_back(std::move(watch));
    }
    std::lock_guard lock(index.mutex);
    index.fallbackWindows.clear();
    for(const auto& item:dockItems){
        if(!item.windows.empty()&&dockImages.needsLoad(item.exe))
            index.fallbackWindows.emplace_back(item.exe,item.windows.front());
    }
}

void App::requestDockIconReload(const std::wstring& exe,bool fresh) {
    if(exe.empty())return;
    auto watch=std::find_if(dockIconWatches.begin(),dockIconWatches.end(),
        [&](const auto& entry){return equal(entry.exe,exe);});
    if(watch==dockIconWatches.end()){
        dockIconWatches.push_back({exe});
        watch=std::prev(dockIconWatches.end());
    }
    dockImages.markRefresh(exe);
    {
        std::lock_guard lock(index.mutex);
        const bool inFlight=std::any_of(index.loading.begin(),index.loading.end(),
            [&](const std::wstring& target){return equal(target,exe);});
        if(inFlight){
            watch->pendingReload=true;
            watch->pendingFresh=watch->pendingFresh||fresh;
            watch->retryAt=ticks()+500;
            return;
        }
        std::erase_if(index.images,[&](const auto& entry){return equal(entry.first,exe);});
        std::erase_if(index.cachedOrder,[&](const std::wstring& target){return equal(target,exe);});
        std::erase_if(index.arrived,[&](const std::wstring& target){return equal(target,exe);});
        std::erase_if(index.fallbackUsed,[&](const std::wstring& target){return equal(target,exe);});
        std::erase_if(index.fresh,[&](const std::wstring& target){return equal(target,exe);});
        if(fresh)index.fresh.push_back(exe);
        std::erase_if(index.fallbackWindows,[&](const auto& entry){return equal(entry.first,exe);});
        if(!dockImages.find(exe)){
            const auto item=std::find_if(dockItems.begin(),dockItems.end(),
                [&](const auto& entry){return equal(entry.exe,exe);});
            if(item!=dockItems.end()&&!item->windows.empty())
                index.fallbackWindows.emplace_back(exe,item->windows.front());
        }
        std::erase_if(index.pending,[&](const std::wstring& target){return equal(target,exe);});
        index.pending.push_front(exe);
        while(index.pending.size()>110)index.pending.pop_back();
    }
    index.work.notify_all();
}

void App::noteDockIconArrivals(const std::vector<std::wstring>& arrived,const std::vector<std::wstring>& fallbacks) {
    constexpr std::array<ULONGLONG,6> backoffs{1000,2000,4000,8000,15000,30000};
    std::vector<std::pair<std::wstring,bool>> reloadNow;
    std::vector<std::wstring> clearFallback;
    for(const auto& item:dockItems){
        const bool wasArrived=std::any_of(arrived.begin(),arrived.end(),
            [&](const std::wstring& target){return equal(target,item.exe);});
        const bool usedFallback=std::any_of(fallbacks.begin(),fallbacks.end(),
            [&](const std::wstring& target){return equal(target,item.exe);});
        if(usedFallback)dockImages.markRefresh(item.exe);
        auto watch=std::find_if(dockIconWatches.begin(),dockIconWatches.end(),
            [&](const auto& entry){return equal(entry.exe,item.exe);});
        if(watch==dockIconWatches.end()){
            dockIconWatches.push_back({item.exe});
            watch=std::prev(dockIconWatches.end());
        }
        if(watch->pendingReload){
            const bool fresh=std::exchange(watch->pendingFresh,false);
            watch->pendingReload=false;
            watch->retryAt=0;
            reloadNow.emplace_back(item.exe,fresh);
            continue;
        }
        if(!dockImages.needsLoad(item.exe)){
            watch->attempts=0;
            watch->retryAt=0;
            clearFallback.push_back(item.exe);
        }else if(wasArrived||usedFallback){
            watch->retryAt=watch->attempts<static_cast<int>(backoffs.size())
                ?ticks()+backoffs[watch->attempts++]:0;
        }
    }
    if(!clearFallback.empty()){
        std::lock_guard lock(index.mutex);
        for(const auto& exe:clearFallback)
            std::erase_if(index.fallbackWindows,[&](const auto& entry){return equal(entry.first,exe);});
    }
    for(const auto& [exe,fresh]:reloadNow)requestDockIconReload(exe,fresh);
}

void App::retryDockIcons() {
    const auto now=ticks();
    std::vector<std::pair<std::wstring,bool>> due;
    for(auto& watch:dockIconWatches){
        if(!watch.retryAt||now<watch.retryAt)continue;
        if(!dockImages.needsLoad(watch.exe)&&!watch.pendingReload){
            watch.retryAt=0;
            watch.attempts=0;
            continue;
        }
        watch.retryAt=0;
        const bool fresh=watch.pendingReload?std::exchange(watch.pendingFresh,false):false;
        watch.pendingReload=false;
        due.emplace_back(watch.exe,fresh);
    }
    for(const auto& [exe,fresh]:due)requestDockIconReload(exe,fresh);
}

void App::checkDockIconFiles() {
    std::vector<PinMigration> migrations;
    for(size_t i=0;i<cfg.pins.size();++i){
        const auto resolved=resolveMissingVersionedPin(cfg.pins[i]);
        if(resolved.empty())continue;
        if(std::any_of(cfg.pins.begin(),cfg.pins.end(),[&](const auto& entry){return equal(entry,resolved);}))continue;
        migrations.push_back({i,cfg.pins[i],resolved});
        cfg.pins[i]=resolved;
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
        refreshWindows();
        for(const auto& move:migrations)
            if(dockImages.needsLoad(move.to))requestDockIconReload(move.to,false);
        return;
    }
    std::vector<std::wstring> reload;
    for(auto& watch:dockIconWatches){
        const auto stamp=readLocalFileStamp(watch.exe);
        if(!stamp.valid)continue;
        if(!watch.known){
            watch.known=true;
            watch.exists=stamp.exists;
            watch.writeTime=stamp.writeTime;
            watch.fileSize=stamp.fileSize;
            continue;
        }
        const bool appeared=!watch.exists&&stamp.exists;
        const bool modified=watch.exists&&stamp.exists&&(watch.writeTime!=stamp.writeTime||watch.fileSize!=stamp.fileSize);
        watch.exists=stamp.exists;
        watch.writeTime=stamp.writeTime;
        watch.fileSize=stamp.fileSize;
        if(!appeared&&!modified)continue;
        for(size_t i=0;i<dockItems.size();++i){
            if(!equal(dockItems[i].exe,watch.exe))continue;
            const auto name=dockAppName(dockItems[i].exe);
            if(!name.empty()&&name!=dockItems[i].name){
                dockItems[i].name=name;
                if(i+1<dockChildren.size())SetWindowTextW(dockChildren[i+1],name.c_str());
            }
            break;
        }
        watch.attempts=0;
        watch.retryAt=0;
        reload.push_back(watch.exe);
    }
    for(const auto& exe:reload)requestDockIconReload(exe,true);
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
    if(!cfg.dockIndicator||full||layoutProfile(activeLayout).hideDock||exiting||IsRectEmpty(&dockRect)){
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
    const bool hidden=full||layoutProfile(activeLayout).hideDock;
    dockPresence=dockState({hidden,dockAlways(),dockUi.overlap,dockUi.forced,dockUi.menuOpen||(tool&&toolType==Tool::apps)});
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
        if(dockMotionEnabled()&&!hidden)startDockMove(target);
        else{dockUi.to=target;finishDockMove();}
        log(show?L"Dock shown":L"Dock hidden");
    }
    if(!full&&((!hidden&&dockUi.overlap&&!dockAlways())||panel!=Panel::closed))
        SetTimer(bar,edgeTimer,dockUi.edgePace=dockEdgePace,nullptr);
    else {KillTimer(bar,edgeTimer);dockUi.edgePace=0;dockUi.edgeSince=0;dockUi.forced=false;}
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
void App::closePreview() {
    dockUi.previewDue=0;
    dockUi.previewHeld={};
    if(bar)KillTimer(bar,dockPreviewTimer);
    hideTip(dockTip);
    if(previewImage&&IsWindowVisible(previewImage))ShowWindow(previewImage,SW_HIDE);
    if(preview&&IsWindowVisible(preview))ShowWindow(preview,SW_HIDE);
    for(auto& tile:previewTiles){
        if(tile.thumbnail)DwmUnregisterThumbnail(tile.thumbnail);
        tile.thumbnail=nullptr;tile.target=nullptr;
    }
    previewWindows.clear();
}
bool App::overDockPreview(POINT point) const {
    if (previewWindows.empty() || !IsWindowVisible(preview)) return false;
    const auto slot = dockUi.hovered;
    if (slot < 0 || static_cast<size_t>(slot) >= dockChildren.size()) return false;
    RECT bounds{}, anchor{};
    return GetWindowRect(preview, &bounds) && GetWindowRect(dockChildren[slot], &anchor) &&
        (dockPreviewContains(bounds, anchor.top, point) || dockPreviewContains(dockUi.previewHeld, anchor.top, point));
}
bool App::pressingDockPreview() const {
    const auto captured = GetCapture();
    return captured && preview && GetParent(captured) == preview;
}
// Called with every new position, and by the preview's timer while the pointer rests.
bool App::reachingDockPreview(int at, POINT point) {
    if (previewWindows.empty() || !IsWindowVisible(preview)) return false;
    const auto now = ticks();
    if (at == dockUi.hovered) {
        dockUi.previewFrom = dockUi.previewReach = point;
        dockUi.previewReachAt = now;
        return false;
    }
    RECT bounds{};
    if (!GetWindowRect(preview, &bounds) || !dockPreviewAhead(bounds, dockUi.previewFrom, point)) return false;
    if (point.y < dockUi.previewReach.y) {
        dockUi.previewReach = point;
        dockUi.previewReachAt = now;
    }
    return now - dockUi.previewReachAt < dockPreviewReachMs;
}

void App::dockPreviewCommand(HWND control) {
    const auto tile = std::find_if(previewTiles.begin(), previewTiles.end(),
        [&](const auto& entry) { return entry.open == control || entry.close == control; });
    if (tile == previewTiles.end() || !IsWindowVisible(preview)) return;
    // Closing the preview clears the tile.
    const auto target = tile->target;
    const bool closing = tile->close == control;
    const auto windows = dockPreviewWindows();
    if (!target || std::find(windows.begin(), windows.end(), target) == windows.end()) return;
    // The list comes from the last window scan. The HWND may since have gone to another app.
    const auto exe = dockItems[dockUi.hovered - 1].exe;
    // With other windows left the preview stays, and is laid out again once this one is gone.
    if (!closing || windows.size() == 1) hoverDock(-1);
    if (closing) {
        if (!matchesDockWindow(target, exe)) return;
        if (!PostMessageW(target, WM_CLOSE, 0, 0)) log(L"Could not close the Dock preview window");
        return;
    }
    if (tool && toolType == Tool::apps) closeTool();
    if (matchesDockWindow(target, exe)) activate(target);
}

std::vector<HWND> App::dockPreviewWindows() const {
    std::vector<HWND> result;
    if(dockUi.hovered<=0||static_cast<size_t>(dockUi.hovered)>dockItems.size())return result;
    // DWM keeps the last picture of a minimized window, or stands in its icon if it was never shown.
    for(const auto hwnd:dockItems[dockUi.hovered-1].windows)
        if(IsWindowVisible(hwnd))result.push_back(hwnd);
    // The Dock lists windows by Z-order. Those on the open preview keep their places when it changes.
    orderDockPreview(result,previewWindows);
    return result;
}
void App::showDockPreview() {
    if(dockUi.hovered<0||static_cast<size_t>(dockUi.hovered)>=dockChildren.size()||!dockUi.shown||dockUi.menuOpen||GetCapture())return;
    RECT anchor{};
    if(!GetWindowRect(dockChildren[dockUi.hovered],&anchor))return;
    auto windows=dockPreviewWindows();
    POINT cursor{};
    RECT held{};
    if(GetCursorPos(&cursor)&&overDockPreview(cursor)&&GetWindowRect(preview,&held))
        UnionRect(&held,&held,&dockUi.previewHeld);
    closePreview();
    previewWindows=std::move(windows);
    dockTip.lines[0]=windowText(dockChildren[dockUi.hovered]);
    const int centerX=anchor.left+width(anchor)/2;
    if(showPreviewTiles(centerX,anchor.top)){
        dockUi.previewHeld=held;
        return;
    }
    placeTip(dockTip,centerX,anchor.top-p(tooltipHeight)-p(13),width(screen.rcMonitor)-2*p(9));
}
bool App::showPreviewTiles(int centerX,LONG anchorTop) {
    if(previewWindows.empty())return false;
    if(!preview)preview=window(previewClass,L"Dock プレビュー",WS_POPUP|WS_CLIPCHILDREN,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
    if(preview&&!previewImage){
        previewImage=window(previewClass,L"Dock キャプチャ",WS_POPUP,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
        if(previewImage)SetWindowLongPtrW(previewImage,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(preview));
    }
    if(!preview||!previewImage)return false;

    const int inset=p(ui::dockPreviewInset),header=p(ui::dockPreviewHeader),gap=p(13);
    const SIZE limit{width(screen.rcMonitor)-2*p(9),anchorTop-screen.rcMonitor.top-gap};
    const SIZE imageLimit{std::min<LONG>(p(250),limit.cx-2*inset),std::min<LONG>(p(166),limit.cy-header-inset)};
    const int minWidth=std::min<LONG>(p(126),limit.cx);
    const auto capacity=dockPreviewCapacity(limit,minWidth,inset,header);
    if(!capacity)return false;
    // The tile takes ownership only after DWM, both buttons and the clipping region are ready.
    using Thumbnail=std::unique_ptr<std::remove_pointer_t<HTHUMBNAIL>,decltype(&DwmUnregisterThumbnail)>;
    struct Capture { HWND window; Thumbnail thumbnail; };
    std::vector<Capture> captures;
    std::vector<SIZE> sizes;
    for(const auto source:previewWindows){
        HTHUMBNAIL handle{};
        if(FAILED(DwmRegisterThumbnail(previewImage,source,&handle)))continue;
        Thumbnail thumbnail(handle,DwmUnregisterThumbnail);
        SIZE natural{};
        if(FAILED(DwmQueryThumbnailSourceSize(handle,&natural))||natural.cx<=0||natural.cy<=0)continue;
        captures.push_back({source,std::move(thumbnail)});
        sizes.push_back(natural);
        if(sizes.size()>capacity)break; // One extra tells the layout that even the smallest grid must be cut.
    }
    const auto grid=dockPreviewGrid(sizes,imageLimit,limit,minWidth,inset,header);
    if(grid.cells.empty())return false;
    const int w=grid.card.cx,h=grid.card.cy;
    const int radius=std::max(0,p(cardCorner())-inset),closeSize=p(ui::dockPreviewClose),edge=p(ui::dockPreviewEdge);
    // One window shows every capture, cut to the pictures so that the titles below stay visible.
    std::unique_ptr<std::remove_pointer_t<HRGN>,decltype(&DeleteObject)> pictures(CreateRectRgn(0,0,0,0),DeleteObject);
    if(!pictures)return false;
    size_t shown=0;
    for(size_t i=0;i<grid.cells.size();++i){
        auto& [source,thumbnail]=captures[i];
        const auto& [cell,image]=grid.cells[i];
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags=DWM_TNP_RECTDESTINATION|DWM_TNP_VISIBLE|DWM_TNP_OPACITY;
        props.fVisible=TRUE;
        props.opacity=255;
        props.rcDestination=image;
        if(FAILED(DwmUpdateThumbnailProperties(thumbnail.get(),&props)))continue;
        if(shown==previewTiles.size()){
            DockPreviewTile added;
            added.open=button(preview,L"",previewOpenId,0,0,0);
            added.close=button(preview,L"",previewCloseId,0,0,0);
            if(!added.open||!added.close){
                if(added.open)DestroyWindow(added.open);
                if(added.close)DestroyWindow(added.close);
                break;
            }
            previewTiles.push_back(added);
        }
        const int iw=width(image),ih=height(image);
        const auto shape=ui::SurfaceShape{iw,ih,std::min(radius,std::min(iw,ih)/2)}.region();
        if(!shape)continue;
        const bool clipped=OffsetRgn(shape,image.left,image.top)!=ERROR&&
            CombineRgn(pictures.get(),pictures.get(),shape,RGN_OR)!=ERROR;
        DeleteObject(shape);
        if(!clipped){closePreview();return false;}
        auto& tile=previewTiles[shown++];
        tile.target=source;tile.thumbnail=thumbnail.release();
        // The app's name is enough for its only window; several are told apart by their titles.
        auto title=previewWindows.size()>1?windowText(source):dockTip.lines[0];
        if(title.empty())title=dockTip.lines[0];
        SetWindowTextW(tile.open,title.c_str());
        SetWindowTextW(tile.close,(title+L" を閉じる").c_str());
        RemovePropW(tile.open,buttonHover);
        SetWindowPos(tile.close,HWND_TOP,cell.right-inset-closeSize,cell.top+inset,closeSize,closeSize,
            SWP_NOACTIVATE|SWP_SHOWWINDOW);
        SetWindowPos(tile.open,tile.close,cell.left+edge,cell.top+edge,width(cell)-2*edge,height(cell)-2*edge,
            SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
    for(size_t i=shown;i<previewTiles.size();++i){
        ShowWindow(previewTiles[i].open,SW_HIDE);
        ShowWindow(previewTiles[i].close,SW_HIDE);
    }
    if(!shown)return false;
    if(!SetWindowRgn(previewImage,pictures.get(),TRUE)){closePreview();return false;}
    pictures.release(); // Owned by Windows from here.
    const int x=std::clamp(centerX-w/2,static_cast<int>(screen.rcMonitor.left)+p(9),
        static_cast<int>(screen.rcMonitor.right)-w-p(9));
    const int y=anchorTop-h-gap;
    crop(preview,w,h,p(cardCorner()));
    if(!SetWindowPos(preview,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW)||
       !SetWindowPos(previewImage,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW)){
        closePreview();return false;
    }
    RedrawWindow(preview,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    SetTimer(bar,dockPreviewTimer,dockPreviewPollMs,nullptr);
    return true;
}
void App::drawPreviewButton(const DRAWITEMSTRUCT& item) {
    const auto rect=item.rcItem;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    ui::fill(item.hDC,rect,materialFor(true).tone);
    const int inset=p(ui::dockPreviewInset);
    if(item.CtlID==previewCloseId){
        ui::card(item.hDC,rect,std::max(0,p(cardCorner())-inset),pressed?RGB(151,28,42):RGB(190,35,55),CLR_INVALID);
        const int size=p(14);
        ui::icon(item.hDC,Glyph::close,
            symbolAt((width(rect)-size)/2,(height(rect)-size)/2,size),RGB(255,255,255));
        return;
    }
    const auto& colors=palette();
    const int edge=p(ui::dockPreviewEdge);
    if(pressed||GetPropW(item.hwndItem,buttonHover))
        ui::card(item.hDC,rect,std::max(0,p(cardCorner())-edge),CLR_INVALID,colors.accent);
    ui::label(item.hDC,windowText(item.hwndItem),
        {inset-edge,-edge,rect.right+edge-2*inset-p(ui::dockPreviewClose),p(ui::dockPreviewHeader)-edge},
        smallFont,colors.text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
}
void App::drawDock(HDC dc,RECT rect) {
    fill(dc,rect,dockGlass?paintKey:palette().base);
    if(!dockGlass)rounded(dc,rect,p(24),palette().line,true);
}
bool App::dockMotionEnabled() const { return animationsEnabled(); }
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
    RECT bounds{}, anchor{};
    if (!IsRectEmpty(&dockUi.previewHeld) && dockUi.hovered >= 0 &&
        static_cast<size_t>(dockUi.hovered) < dockChildren.size() &&
        GetWindowRect(preview, &bounds) && GetWindowRect(dockChildren[dockUi.hovered], &anchor))
        dockUi.previewHeld = dockPreviewHeld(dockUi.previewHeld, bounds, anchor.top, point);
    if (at < 0 && (overDockPreview(point) || pressingDockPreview())) return;
    if (reachingDockPreview(at, point)) return;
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
    settingsChanged();refreshWindows();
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
        ui::card(dc,symbolAt(mid-box/2,centerY-box/2,box),p(ui::groupRadius),isHover?c.hover:c.card,c.line);
        const int glyph=std::min(p(20),box);
        ui::icon(dc,Glyph::grid,symbolAt(mid-glyph/2,centerY-glyph/2,glyph),c.accent);
    }else if(at>0&&static_cast<size_t>(at)<=dockItems.size()){
        const auto& app=dockItems[at-1];
        const auto iconArea=symbolAt((width(r)-size)/2,(height(r)-size)/2-p(3),size);
        const auto* image=dockImages.find(app.exe);
        if(!image||!DockImages::draw(dc,iconArea,*image))paint.centered(Glyph::apps,p(21),c.quiet);
        const bool running=!app.windows.empty();
        const bool front=std::find(app.windows.begin(),app.windows.end(),dockForeground)!=app.windows.end();
        if(running)ui::card(dc,{mid-p(front?6:2),bottom-p(4),mid+p(front?6:2),bottom},p(2),front?c.accent:c.quiet);
    }
}
} // namespace dx
