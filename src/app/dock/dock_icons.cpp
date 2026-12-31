// The icons of the Dock: watching the files of the apps, and reading an icon again after an update.
#include "app/app.h"
#include "app/dock/dock_pins.h"
#include "app/dock/dock_shared.h"
#include "app/saved_apps.h"

namespace dx {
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
} // namespace dx
