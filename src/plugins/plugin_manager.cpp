#include "plugins/plugin_manager.h"

namespace dx {
namespace {
constexpr DWORD drainMs=100,renderMs=250;
// An open panel answers sooner than the top bar, and takes slider values no faster than this.
constexpr DWORD panelRenderMs=50,sliderMs=50;
constexpr size_t panelInputLimit=16;

struct Owner {
    std::wstring id;
    uint64_t generation{};
    HANDLE command=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    HANDLE arrival=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    std::mutex mutex;
    std::vector<std::wstring> buttons;
    std::stop_source cancel;
    std::atomic<ULONGLONG> deadline{};
    std::atomic<bool> done{},settingsDirty{};
    std::thread worker;

    ~Owner() {
        if(worker.joinable())worker.join();
        if(command)CloseHandle(command);
        if(arrival)CloseHandle(arrival);
    }
    void stop(ULONGLONG due) {
        if(cancel.stop_requested())return;
        deadline=due;
        cancel.request_stop();
        SetEvent(command);
    }
    void press(std::wstring button) {
        std::lock_guard lock(mutex);
        if(buttons.size()<16)buttons.push_back(std::move(button));
        SetEvent(command);
    }
};

bool hasButton(const PluginStatus& status,std::wstring_view id) {
    return std::any_of(status.items.begin(),status.items.end(),[&](const PluginItem& item){
        return item.type==PluginItemType::button&&item.id==id;
    });
}
}

PluginManager::PluginManager(fs::path root,std::function<void()> changed,PluginLimits limits,PluginLogSink logged,fs::path profile,
    PluginHostInfo host)
    :root_(std::move(root)),limits_(limits),profile_(std::move(profile)),host_(std::move(host)),logged_(std::move(logged)),
    changed_(std::move(changed)) {
    wake_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(wake_)worker_=std::thread([this]{run();});
}
PluginManager::~PluginManager() {
    quit();
    if(worker_.joinable())worker_.join();
    if(wake_)CloseHandle(wake_);
}
void PluginManager::quit() {
    {
        std::lock_guard lock(mutex_);
        changed_=nullptr;
        quit_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setEnabled(std::vector<std::wstring> ids) {
    {
        std::lock_guard lock(mutex_);
        if(!wake_){
            status_.clear();
            for(auto& id:ids)status_.push_back({std::move(id),PluginState::failed,L"the plugins could not be run"});
            if(changed_)changed_();
            return;
        }
        wanted_=std::move(ids);
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setTheme(PluginTheme theme) {
    {
        std::lock_guard lock(mutex_);
        if(theme_==theme)return;
        theme_=theme;
        themeDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::settingsChanged(std::wstring id) {
    {
        std::lock_guard lock(mutex_);
        if(reloadSettings_.size()>=pluginMaxRunning||
            std::find(reloadSettings_.begin(),reloadSettings_.end(),id)!=reloadSettings_.end())return;
        reloadSettings_.push_back(std::move(id));
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::retry() {
    {
        std::lock_guard lock(mutex_);
        retry_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::restart(std::wstring id) {
    {
        std::lock_guard lock(mutex_);
        if(std::find(restart_.begin(),restart_.end(),id)==restart_.end()&&restart_.size()<pluginMaxRunning)
            restart_.push_back(std::move(id));
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::press(std::wstring id,std::wstring button,uint64_t generation) {
    {
        std::lock_guard lock(mutex_);
        const auto current=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& status){return status.id==id;});
        if(current==status_.end()||current->state!=PluginState::running||
            (generation&&generation!=current->generation)||!hasButton(*current,button))return;
        const auto count=std::count_if(pressed_.begin(),pressed_.end(),[&](const Press& p){return p.generation==current->generation;});
        if(count>=16)return;
        pressed_.push_back({current->generation,std::move(button)});
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::openPanel(std::wstring id,std::wstring panel) {
    if(!luardex::wire::buttonId(panel))return;
    {
        std::lock_guard lock(mutex_);
        panel_=PanelRequest{std::move(id),std::move(panel),++sequence_};
        inputs_.clear();
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::closePanel() {
    {
        std::lock_guard lock(mutex_);
        if(!panel_)return;
        panel_.reset();
        inputs_.clear();
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
uint64_t PluginManager::panelInput(const std::wstring& id,PluginPanelInput input) {
    uint64_t number=0;
    {
        std::lock_guard lock(mutex_);
        if(!panel_||panel_->plugin!=id)return 0;
        const auto current=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& status){return status.id==id;});
        if(current==status_.end()||current->state!=PluginState::running||!current->panel||
            current->panel->id!=panel_->panel||!current->panel->view)return 0;
        const auto* part=viewPart(*current->panel->view,input.id);
        if(!part||part->disabled)return 0;
        const bool plain=!input.number&&!input.on&&input.item.empty();
        bool fits=false;
        switch(part->type){
        case ViewType::button: fits=plain; break;
        case ViewType::toggle: fits=input.on&&!input.number&&input.item.empty(); break;
        case ViewType::slider: fits=input.number&&!input.on&&input.item.empty()&&
            *input.number>=part->minimum&&*input.number<=part->maximum; break;
        case ViewType::list: fits=!input.number&&!input.on&&std::any_of(part->entries.begin(),part->entries.end(),
            [&](const ViewEntry& entry){return entry.id==input.item;}); break;
        default: break;
        }
        if(!fits)return 0;
        // A newer value takes the place of one not yet sent, at the end so that the numbers stay in order.
        if(input.number)std::erase_if(inputs_,[&](const PanelInput& waiting){
            return waiting.input.number&&waiting.input.id==input.id;
        });
        if(inputs_.size()>=panelInputLimit)return 0;
        number=++sequence_;
        inputs_.push_back({number,std::move(input)});
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
    return number;
}
std::vector<PluginStatus> PluginManager::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}
void PluginManager::publish(const PluginStatus& status) {
    std::lock_guard lock(mutex_);
    const auto at=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& current){
        return current.generation==status.generation;
    });
    if(at!=status_.end()&&*at!=status){
        *at=status;
        if(changed_)changed_();
    }
}
void PluginManager::run() {
    winrt::init_apartment();
    std::vector<std::unique_ptr<Owner>> owners;
    owners.reserve(pluginMaxRunning);
    uint64_t generation=0;
    while(!quit_){
        if(WaitForSingleObject(wake_,INFINITE)!=WAIT_OBJECT_0||quit_)break;
        std::vector<Press> buttons;
        std::vector<PluginStatus> snapshot;
        std::vector<std::wstring> reload;
        bool themeChanged=false,panelChanged=false;
        {
            std::lock_guard lock(mutex_);
            const bool again=std::exchange(retry_,false);
            const auto restart=std::exchange(restart_,{});
            if(wanted_||again||!restart.empty()){
                std::vector<PluginStatus> next;
                std::vector<std::wstring> ids;
                if(wanted_){ids=std::move(*wanted_);wanted_.reset();}
                else for(const auto& status:status_)ids.push_back(status.id);
                for(auto& id:ids){
                    if(std::any_of(next.begin(),next.end(),[&](const PluginStatus& p){return p.id==id;}))continue;
                    auto old=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& p){return p.id==id;});
                    if(old!=status_.end()&&!(again&&old->state==PluginState::failed)&&
                        std::find(restart.begin(),restart.end(),id)==restart.end()){
                        next.push_back(*old);
                    }else{
                        if(panel_&&panel_->plugin==id)inputs_.clear(); // They were for the previous process.
                        PluginStatus added;
                        added.id=std::move(id);
                        added.generation=++generation;
                        if(next.size()>=pluginMaxRunning){
                            added.state=PluginState::failed;
                            added.error=L"too many plugins are turned on";
                            added.code=PluginError::capacity;
                            added.phase=L"validate";
                        }
                        next.push_back(std::move(added));
                    }
                }
                // A plugin that was turned off does not get its panel back when turned on again.
                if(panel_&&std::none_of(next.begin(),next.end(),[&](const PluginStatus& p){return p.id==panel_->plugin;})){
                    panel_.reset();
                    inputs_.clear();
                }
                if(next!=status_){
                    status_=std::move(next);
                    if(changed_)changed_();
                }
            }
            snapshot=status_;
            buttons.swap(pressed_);
            reload.swap(reloadSettings_);
            themeChanged=std::exchange(themeDirty_,false);
            panelChanged=std::exchange(panelDirty_,false);
        }
        std::erase_if(owners,[](const auto& owner){return owner->done.load();});
        const auto deadline=GetTickCount64()+limits_.stopMs;
        for(auto& owner:owners){
            if(std::none_of(snapshot.begin(),snapshot.end(),[&](const PluginStatus& status){
                return status.generation==owner->generation;
            }))owner->stop(deadline);
        }
        for(auto& owner:owners){
            const bool settings=std::find(reload.begin(),reload.end(),owner->id)!=reload.end();
            if(settings)owner->settingsDirty=true;
            if(settings||themeChanged||panelChanged)SetEvent(owner->command);
        }
        for(auto& button:buttons){
            for(auto& owner:owners)
                if(!owner->cancel.stop_requested()&&owner->generation==button.generation)
                    owner->press(std::move(button.button));
        }
        std::optional<std::vector<PluginManifestResult>> found;
        for(auto& status:snapshot){
            if(quit_||owners.size()>=pluginMaxRunning)break;
            if(status.state!=PluginState::starting||std::any_of(owners.begin(),owners.end(),[&](const auto& owner){
                return owner->id==status.id;
            }))continue;
            if(!found)found=discoverPlugins(root_);
            const auto entry=std::find_if(found->begin(),found->end(),[&](const PluginManifestResult& candidate){
                return candidate.manifest&&candidate.manifest->id==status.id;
            });
            auto owner=std::make_unique<Owner>();
            std::wstring unmet;
            if(entry!=found->end())unmet=pluginUnmetRequirement(*entry->manifest,host_);
            const bool unsupported=entry!=found->end()&&(!unmet.empty()||!entry->manifest->offers(L"topbar"));
            if(entry==found->end())status.error=L"the plugin was not found in the plugins folder";
            else if(!unmet.empty())status.error=unmet; // Says more than the missing topbar would.
            else if(unsupported)status.error=L"this app requires a topbar contribution";
            else if(!owner->command||!owner->arrival)status.error=L"the plugin could not be watched";
            if(!status.error.empty()){
                status.state=PluginState::failed;
                status.code=entry==found->end()?PluginError::manifest:
                    unsupported?PluginError::unsupported:PluginError::launch;
                status.phase=L"validate";
                publish(status);
                continue;
            }
            owner->id=status.id;
            owner->generation=status.generation;
            auto& slot=*owner;
            try{
                slot.worker=std::thread([this,&slot,status,manifest=*entry->manifest]() mutable {
                    winrt::init_apartment();
                    const auto fresh=loadPluginManifest(manifest.folder);
                    const bool usable=fresh.manifest&&fresh.manifest->id==status.id&&fresh.manifest->offers(L"topbar");
                    std::optional<PluginEntryFile> entry; // Held from the check until the program has started.
                    if(usable&&!profile_.empty())entry.emplace(fresh.manifest->entry);
                    if(!usable||!pluginApproved(profile_,*fresh.manifest,entry?entry->sha256():std::wstring{})){
                        status.error=usable?L"再承認が必要です。オフにしてからオンにしてください。":
                            L"the manifest changed; verify the plugin and enable it again";
                        status.state=PluginState::failed;
                        status.code=PluginError::manifest;
                        status.phase=L"validate";
                        publish(status);
                    }else{
                        manifest=*fresh.manifest;
                        status.name=manifest.name;
                        PluginProcess process(manifest,limits_,slot.cancel.get_token(),host_);
                        process.signalOnArrival(slot.arrival);
                        PluginLogBudget budget;
                        const auto forward=[&]{
                            for(auto& line:process.takeLog()){
                                if(!logged_)continue;
                                const auto verdict=budget.admit(GetTickCount64());
                                if(verdict==PluginLogBudget::Verdict::drop)continue;
                                if(verdict==PluginLogBudget::Verdict::note)line=L"(more lines within this minute are not kept)";
                                for(auto& c:line)if(c<32||c==127)c=L' ';
                                std::lock_guard lock(logMutex_);
                                logged_(status.id,line);
                            }
                        };
                        std::optional<PluginTheme> previousTheme;
                        std::optional<std::vector<PluginValue>> previousValues;
                        const auto states=[&](bool readSettings){
                            bool updated=false;
                            if(readSettings&&manifest.settings){
                                const auto values=loadPluginValues(profile_,manifest);
                                if(previousValues!=values.values){
                                    updated=process.sendEvent(L"settings.changed",pluginValuesEvent(manifest,values));
                                    previousValues=values.values;
                                }
                            }
                            if(manifest.has(L"events:theme")){
                                std::optional<PluginTheme> theme;
                                {
                                    std::lock_guard lock(mutex_);
                                    theme=theme_;
                                }
                                if(theme&&theme!=previousTheme){
                                    updated=process.sendEvent(L"theme.changed",pluginThemeEvent(*theme))||updated;
                                    previousTheme=theme;
                                }
                            }
                            return updated;
                        };
                        const bool started=process.start();
                        entry.reset();
                        if(started){
                            if(!slot.cancel.stop_requested())states(true);
                            status.pid=process.processId();
                            bool stale=true,arrived=false,panelStale=false;
                            ULONGLONG rendered=0,drained=0,panelRendered=0,sliderSent=0;
                            uint64_t opened=0,delivered=0; // The open request and the input last passed on.
                            std::wstring openedPanel;        // Empty while closed.
                            while(!slot.cancel.stop_requested()){
                                const auto now=GetTickCount64();
                                if(states(slot.settingsDirty.exchange(false)))stale=panelStale=true;
                                if(!process.running()||!process.connected()||!process.error().empty())break;
                                if(stale&&(!rendered||now>=rendered+renderMs)){
                                    rendered=now;
                                    stale=false;
                                    auto items=process.render(L"topbar");
                                    if(!items)break;
                                    if(slot.cancel.stop_requested())break;
                                    if(!manifest.offers(L"panel"))for(auto& item:*items)item.panel.clear();
                                    status.items=std::move(*items);
                                    status.state=PluginState::running;
                                    publish(status);
                                }
                                std::vector<std::wstring> actions;
                                {
                                    std::lock_guard lock(slot.mutex);
                                    actions.swap(slot.buttons);
                                }
                                for(const auto& action:actions){
                                    if(slot.cancel.stop_requested())break;
                                    if(hasButton(status,action))process.sendAction(action);
                                }
                                bool sliderWaiting=false;
                                if(manifest.offers(L"panel")){
                                    std::optional<PanelRequest> wanted;
                                    {
                                        std::lock_guard lock(mutex_);
                                        if(panel_&&panel_->plugin==status.id)wanted=panel_;
                                    }
                                    if((wanted?wanted->sequence:0)!=opened){
                                        if(!openedPanel.empty())process.sendPanelState(openedPanel,false);
                                        opened=wanted?wanted->sequence:0;
                                        openedPanel=wanted?wanted->panel:std::wstring{};
                                        status.panel.reset();
                                        panelStale=wanted.has_value();
                                        panelRendered=0;
                                        if(wanted){
                                            process.sendPanelState(openedPanel,true);
                                            status.panel=PluginPanelState{openedPanel};
                                        }
                                        publish(status);
                                    }
                                    std::vector<PanelInput> inputs;
                                    if(wanted){
                                        std::lock_guard lock(mutex_);
                                        // The request may have changed since it was read.
                                        while(panel_&&panel_->sequence==opened&&!inputs_.empty()){
                                            if(inputs_.front().input.number){
                                                if(sliderSent&&now<sliderSent+sliderMs){sliderWaiting=true;break;}
                                                sliderSent=now;
                                            }
                                            inputs.push_back(std::move(inputs_.front()));
                                            inputs_.erase(inputs_.begin());
                                        }
                                    }
                                    for(const auto& sent:inputs){
                                        if(process.sendPanelInput(openedPanel,sent.input))delivered=sent.sequence;
                                    }
                                    if(panelStale&&!openedPanel.empty()&&(!panelRendered||now>=panelRendered+panelRenderMs)){
                                        panelRendered=now;
                                        panelStale=false;
                                        const auto reflected=delivered;
                                        auto view=process.renderPanel(openedPanel);
                                        if(!view||slot.cancel.stop_requested())break;
                                        status.panel=PluginPanelState{openedPanel,
                                            std::make_shared<const ViewNode>(std::move(*view)),reflected};
                                        publish(status);
                                    }
                                }
                                if(arrived&&now>=drained+drainMs){
                                    arrived=false;
                                    drained=now;
                                    if(process.takeInvalidated())stale=panelStale=true;
                                    forward();
                                    continue;
                                }
                                if(!process.error().empty())break;
                                const auto timeoutAt=[&](ULONGLONG due){
                                    const auto tick=GetTickCount64();
                                    return tick<due?static_cast<DWORD>(due-tick):0;
                                };
                                DWORD timeout=stale?timeoutAt(rendered+renderMs):INFINITE;
                                if(arrived)timeout=std::min(timeout,timeoutAt(drained+drainMs));
                                if(panelStale&&!openedPanel.empty())
                                    timeout=std::min(timeout,timeoutAt(panelRendered+panelRenderMs));
                                if(sliderWaiting)timeout=std::min(timeout,timeoutAt(sliderSent+sliderMs));
                                HANDLE events[]{slot.command,process.processHandle(),slot.arrival};
                                const auto result=WaitForMultipleObjects(arrived?2:3,events,FALSE,timeout);
                                if(result==WAIT_OBJECT_0+2)arrived=true;
                                if(result==WAIT_OBJECT_0+1||result==WAIT_FAILED)break;
                            }
                        }
                        forward();
                        if(slot.cancel.stop_requested()){
                            process.requestStop();
                            const auto now=GetTickCount64(),due=slot.deadline.load();
                            process.waitForExit(now<due?static_cast<DWORD>(due-now):0);
                        }else{
                            status.error=process.error();
                            status.code=process.errorCode();
                            status.phase=process.errorPhase();
                            if(status.error.empty()){
                                status.error=L"the plugin exited";
                                status.code=PluginError::exited;
                                status.phase=L"running";
                            }
                            status.state=PluginState::failed;
                            status.pid=0;
                            status.items.clear();
                            status.panel.reset();
                            process.stop();
                            publish(status);
                        }
                    }
                    winrt::uninit_apartment();
                    slot.done=true;
                    SetEvent(wake_);
                });
                owners.push_back(std::move(owner));
            }catch(const std::system_error&){
                status.state=PluginState::failed;
                status.error=L"the plugin worker could not be started";
                status.code=PluginError::launch;
                status.phase=L"initialize";
                publish(status);
            }
        }
    }
    // Signal all owners first. Each owner uses this same shutdown deadline before closing its job.
    const auto deadline=GetTickCount64()+limits_.stopMs;
    for(auto& owner:owners)owner->stop(deadline);
    owners.clear();
    winrt::uninit_apartment();
}
}
