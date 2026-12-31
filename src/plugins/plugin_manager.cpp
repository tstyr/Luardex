#include "plugins/plugin_manager.h"
#include "plugins/plugin_reason.h"
#include "core/worker_apartment.h"
#include "plugins/plugin_typing.h"
#include "plugins/widget_idle.h"
#include <array>

namespace dx {
namespace {
constexpr DWORD drainMs=100,renderMs=250;
constexpr DWORD eventMs=250; // Media and foreground are sent at most this often.
// An open panel answers sooner than the top bar, and takes slider values no faster than this.
constexpr DWORD panelRenderMs=50,sliderMs=50;
constexpr size_t panelInputLimit=16; // Also the waiting inputs of one plugin's widgets.
constexpr DWORD widgetRenderMs=1000;
// Whether a view has the art of the track, which the host draws.
bool showsArt(const ViewNode& node) {
    return node.type==ViewType::image||std::any_of(node.children.begin(),node.children.end(),showsArt);
}
constexpr DWORD sampleMs=1000;

// Whether the view has an enabled part that this input can come from.
bool viewTakes(const ViewNode& view,const PluginPanelInput& input) {
    const auto* part=viewPart(view,input.id);
    if(!part||part->disabled)return false;
    if(part->type==ViewType::field)return input.text&&!input.number&&!input.on&&input.item.empty()&&
        (input.committed||part->live)&&luardex::wire::plainText(*input.text,luardex::wire::fieldUnits);
    if(input.text||input.committed)return false;
    const bool plain=!input.number&&!input.on&&input.item.empty();
    switch(part->type){
    case ViewType::button: return plain;
    case ViewType::toggle: return input.on&&!input.number&&input.item.empty();
    case ViewType::slider: return input.number&&!input.on&&input.item.empty()&&
        *input.number>=part->minimum&&*input.number<=part->maximum;
    case ViewType::list: return !input.number&&!input.on&&std::any_of(part->entries.begin(),part->entries.end(),
        [&](const ViewEntry& entry){return entry.id==input.item;});
    default: return false;
    }
}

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

std::vector<PluginQuickAction> declaredActions(const PluginManifest& manifest) {
    std::vector<PluginQuickAction> result;
    for(const auto& action:manifest.quickActions)
        result.push_back({manifest.id,manifest.name,action.id,action.label,action.description,action.glyph});
    return result;
}
bool hasButton(const PluginStatus& status,std::wstring_view id) {
    return std::any_of(status.items.begin(),status.items.end(),[&](const PluginItem& item){
        return item.type==PluginItemType::button&&item.id==id;
    });
}
// What one plugin is sent: what it declares, less what the user has stopped.
struct PluginTold {
    bool theme{},media{},window{},power{},display{},network{},apps{},weather{},query{};
    bool operator==(const PluginTold&) const=default;
};
PluginTold pluginTold(const PluginManifest& manifest,const std::vector<std::wstring>& stopped) {
    const auto may=[&](std::wstring_view permission){
        return manifest.has(permission)&&std::find(stopped.begin(),stopped.end(),permission)==stopped.end();
    };
    return {may(L"events:theme"),may(L"events:media"),may(L"events:window"),may(L"events:power"),
        may(L"events:display"),may(L"events:network"),may(L"events:apps"),may(L"events:weather"),may(L"launcher:query")};
}
}

PluginManager::PluginManager(fs::path root,std::function<void()> changed,PluginLimits limits,PluginLogSink logged,fs::path profile,
    PluginHostInfo host,std::function<ULONGLONG()> clock)
    :root_(std::move(root)),limits_(limits),profile_(std::move(profile)),host_(std::move(host)),logged_(std::move(logged)),
    clock_(clock?std::move(clock):std::function<ULONGLONG()>([]{return GetTickCount64();})),changed_(std::move(changed)) {
    wake_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    if(!wake_)return;
    try{
        worker_=std::thread([this]{run();});
    }catch(const std::system_error&){
        // setEnabled reports the same failure as when the event could not be created.
        CloseHandle(std::exchange(wake_,nullptr));
    }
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
void PluginManager::startupFailedLocked(std::vector<std::wstring> ids) {
    status_.clear();
    for(auto& id:ids)status_.push_back({std::move(id),PluginState::failed,L"the plugins could not be run"});
    if(changed_)changed_();
}
void PluginManager::setEnabled(std::vector<std::wstring> ids) {
    {
        std::lock_guard lock(mutex_);
        if(!wake_||startupFailed_){
            startupFailedLocked(std::move(ids));
            return;
        }
        wanted_=std::move(ids);
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setStops(std::vector<std::wstring> stops) {
    {
        std::lock_guard lock(mutex_);
        if(stops_==stops)return;
        // What is in the search box now was there while these were stopped. A plugin that is busy would otherwise
        // be asked about it when one is stopped and allowed again before it looks.
        const auto query=pluginStopKey({},L"launcher:query");
        for(const auto& stop:stops_){
            if(stop.ends_with(query))queryStopped_[stop.substr(0,stop.size()-query.size())]=searchGeneration_;
            if(std::find(stops.begin(),stops.end(),stop)==stops.end())++allowedAgain_[stop];
        }
        stops_=std::move(stops);
        eventsDirty_=true; // Wakes the owners, each of which reads its own again.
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
void PluginManager::setMedia(PluginMedia media) {
    {
        std::lock_guard lock(mutex_);
        if(media_==media)return;
        // Another track: a widget that shows its art is soon to draw what belongs with it (widgetDue).
        const bool track=!widgets_.empty()&&(!media_||media_->title!=media.title||media_->artist!=media.artist);
        media_=std::move(media);
        if(track){++tracks_;panelDirty_=true;}
        if(mediaListeners_)eventsDirty_=true; // A plugin that starts later reads it then.
        else if(!track)return;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setForeground(std::wstring app) {
    {
        std::lock_guard lock(mutex_);
        if(!windowListeners_||foreground_==app)return;
        foreground_=std::move(app);
        eventsDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setPower(PluginPower power) {
    {
        std::lock_guard lock(mutex_);
        if(power_==power)return;
        power_=std::move(power);
        if(!systemListeners_)return; // A plugin that starts later reads it then.
        eventsDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setDisplay(PluginDisplay display) {
    {
        std::lock_guard lock(mutex_);
        if(display_==display)return;
        display_=display;
        if(!systemListeners_)return;
        eventsDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setNetwork(PluginNetwork network) {
    {
        std::lock_guard lock(mutex_);
        if(!networkListeners_||network_==network)return;
        network_=std::move(network);
        eventsDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setApps(std::vector<std::wstring> paths) {
    auto names=pluginAppNames(std::move(paths));
    {
        std::lock_guard lock(mutex_);
        if(!appListeners_||apps_==names)return;
        apps_=std::move(names);
        eventsDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setWeather(PluginWeather weather) {
    {
        std::lock_guard lock(mutex_);
        if(weather_==weather)return;
        weather_=std::move(weather);
        if(!weatherListeners_)return; // A plugin that starts later reads it then.
        eventsDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
bool PluginManager::wantsNetwork() const {
    std::lock_guard lock(mutex_);
    return networkListeners_>0;
}
bool PluginManager::wantsApps() const {
    std::lock_guard lock(mutex_);
    return appListeners_>0;
}
bool PluginManager::needsNetwork() const {
    std::lock_guard lock(mutex_);
    return networkListeners_>0&&!network_;
}
bool PluginManager::needsApps() const {
    std::lock_guard lock(mutex_);
    return appListeners_>0&&!apps_;
}
bool PluginManager::wantsForeground() const {
    std::lock_guard lock(mutex_);
    return windowListeners_>0;
}
void PluginManager::setSceneSuspended(bool suspended) {
    {
        std::lock_guard lock(mutex_);
        if(sceneSuspended_==suspended)return;
        sceneSuspended_=suspended;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setIdleHibernateMs(uint64_t ms) {
    {
        std::lock_guard lock(mutex_);
        if(idleMs_==ms)return;
        idleMs_=ms;
    }
    if(wake_)SetEvent(wake_);
}
std::vector<PluginQuickAction> PluginManager::quickActions() const {
    std::lock_guard lock(mutex_);
    std::vector<PluginQuickAction> result;
    for(const auto& status:status_)for(auto action:status.actions){
        action.enabled=status.state!=PluginState::failed&&status.state!=PluginState::recovering;
        if(const auto run=actions_.find({action.plugin,action.id});run!=actions_.end()){
            action.state=run->second.state;
            action.message=run->second.message;
        }
        // Not to be taken for one that stays unusable.
        if(status.state==PluginState::recovering&&action.message.empty())action.message=L"まもなく再開します";
        result.push_back(std::move(action));
    }
    return result;
}
void PluginManager::runQuickAction(const std::wstring& plugin,const std::wstring& action) {
    {
        std::lock_guard lock(mutex_);
        const auto status=std::find_if(status_.begin(),status_.end(),
            [&](const PluginStatus& each){return each.id==plugin;});
        if(status==status_.end()||status->state==PluginState::failed||status->state==PluginState::recovering||
            std::none_of(status->actions.begin(),
            status->actions.end(),[&](const PluginQuickAction& each){return each.id==action;}))return;
        auto& run=actions_[{plugin,action}];
        if(run.state==PluginQuickActionState::running)return;
        run={PluginQuickActionState::running,{},true};
        panelDirty_=true; // Wakes the owners.
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::settingsChanged(std::wstring id) {
    {
        std::lock_guard lock(mutex_);
        if(reloadSettings_.size()>=pluginMaxStandby||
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
        if(std::find(restart_.begin(),restart_.end(),id)==restart_.end()&&restart_.size()<pluginMaxStandby)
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
        touched_[id]=current->generation;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::openPanel(std::wstring id,std::wstring panel) {
    if(!luardex::wire::buttonId(panel))return;
    {
        std::lock_guard lock(mutex_);
        leavePanel();
        panel_=PanelRequest{std::move(id),std::move(panel),++sequence_};
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::closePanel() {
    {
        std::lock_guard lock(mutex_);
        if(!panel_)return;
        leavePanel();
        panel_.reset();
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::leavePanel() {
    // What was typed still goes to the plugin. Presses, switches and sliders go with the panel.
    if(panel_)for(auto& waiting:inputs_){
        if(!waiting.input.text)continue;
        if(leftInputs_.size()>=panelInputLimit)leftInputs_.erase(leftInputs_.begin());
        leftInputs_.push_back({panel_->plugin,panel_->panel,std::move(waiting.input)});
    }
    inputs_.clear();
}
uint64_t PluginManager::panelInput(const std::wstring& id,PluginPanelInput input) {
    uint64_t number=0;
    {
        std::lock_guard lock(mutex_);
        if(!panel_||panel_->plugin!=id)return 0;
        const auto current=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& status){return status.id==id;});
        if(current==status_.end()||current->state!=PluginState::running||!current->panel||
            current->panel->id!=panel_->panel||!current->panel->view)return 0;
        if(!viewTakes(*current->panel->view,input))return 0;
        // A newer value takes the place of one not yet sent, at the end so that the numbers stay in order.
        dropOvertaken(inputs_,input,[](const PanelInput&){return true;});
        if(inputs_.size()>=panelInputLimit)return 0;
        number=++sequence_;
        inputs_.push_back({number,std::move(input)});
        touched_[id]=current->generation;
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
    return number;
}
void PluginManager::setWidgets(std::vector<PluginWidgetRequest> widgets) {
    std::vector<PluginWidgetRequest> next;
    const auto same=[](const auto& a,const auto& b){return a.plugin==b.plugin&&a.widget==b.widget;};
    for(auto& request:widgets){
        if(next.size()>=pluginWidgetsShown)break;
        if(std::none_of(next.begin(),next.end(),[&](const PluginWidgetRequest& other){return same(other,request);}))
            next.push_back(std::move(request));
    }
    {
        std::lock_guard lock(mutex_);
        if(next==widgets_)return;
        // What a widget that leaves showed is kept, for what is pressed on it right after it returns.
        for(const auto& old:widgets_){
            if(std::any_of(next.begin(),next.end(),[&](const PluginWidgetRequest& request){return same(request,old);}))
                continue;
            for(const auto& status:status_)if(status.id==old.plugin)for(const auto& state:status.widgets){
                if(state.id!=old.widget||!state.view)continue;
                std::erase_if(leftWidgets_,[&](const LeftWidget& left){return same(left,old);});
                leftWidgets_.push_back({old.plugin,old.widget,status.generation,state.view});
            }
        }
        widgets_=std::move(next);
        std::erase_if(widgetInputs_,[&](const WidgetInput& waiting){
            return std::none_of(widgets_.begin(),widgets_.end(),
                [&](const PluginWidgetRequest& request){return same(request,waiting);});
        });
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setWidgetSaving(bool on) {
    {
        std::lock_guard lock(mutex_);
        if(widgetSaving_==on)return;
        widgetSaving_=on;
        panelDirty_=true; // A widget that waits is due at another time now.
    }
    if(wake_)SetEvent(wake_);
}
uint64_t PluginManager::widgetInput(const std::wstring& id,const std::wstring& widget,PluginPanelInput input) {
    uint64_t number=0;
    {
        std::lock_guard lock(mutex_);
        if(std::none_of(widgets_.begin(),widgets_.end(),[&](const PluginWidgetRequest& request){
            return request.plugin==id&&request.widget==widget;
        }))return 0;
        const auto current=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& status){return status.id==id;});
        if(current==status_.end()||current->state!=PluginState::running)return 0;
        const auto shown=std::find_if(current->widgets.begin(),current->widgets.end(),
            [&](const PluginWidgetState& state){return state.id==widget;});
        auto view=shown!=current->widgets.end()?shown->view:nullptr;
        // Just asked for again and not drawn yet: the user still sees what it showed when it left.
        if(!view)for(const auto& left:leftWidgets_)
            if(left.plugin==id&&left.widget==widget&&left.generation==current->generation)view=left.view;
        if(!view||!viewTakes(*view,input))return 0;
        dropOvertaken(widgetInputs_,input,[&](const WidgetInput& waiting){
            return waiting.plugin==id&&waiting.widget==widget;
        });
        if(static_cast<size_t>(std::count_if(widgetInputs_.begin(),widgetInputs_.end(),
            [&](const WidgetInput& waiting){return waiting.plugin==id;}))>=panelInputLimit)return 0;
        number=++sequence_;
        widgetInputs_.push_back({number,id,widget,std::move(input)});
        touched_[id]=current->generation;
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
    return number;
}
uint64_t PluginManager::setSearch(std::wstring query) {
    if(query.size()>luardex::wire::searchQueryUnits||std::all_of(query.begin(),query.end(),[](wchar_t c){return iswspace(c);}))
        query.clear();
    uint64_t generation=0;
    {
        std::lock_guard lock(mutex_);
        // The same text for other targets is a new question.
        if(query==searchQuery_&&(query.empty()||(searchRoutes_.size()==1&&searchRoutes_.front()==searchTargets_)))
            return searchGeneration_;
        searchQuery_=std::move(query);
        searchRoutes_.assign(1,searchTargets_);
        generation=++searchGeneration_;
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
    return generation;
}
void PluginManager::setSearchTargets(std::vector<std::wstring> pluginIds) {
    {
        std::lock_guard lock(mutex_);
        if(searchTargets_==pluginIds)return;
        searchTargets_=std::move(pluginIds);
        if(searchQuery_.empty()||std::find(searchRoutes_.begin(),searchRoutes_.end(),searchTargets_)!=searchRoutes_.end())
            return; // The next text is given for them.
        searchRoutes_.push_back(searchTargets_);
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
bool PluginManager::searchRouted(const std::wstring& plugin) const {
    return searchQuery_.empty()||std::all_of(searchRoutes_.begin(),searchRoutes_.end(),
        [&](const auto& targets){return isSearchTargetAllowed(plugin,targets);});
}
bool PluginManager::activateSearch(const std::wstring& id,const std::wstring& result,uint64_t generation) {
    {
        std::lock_guard lock(mutex_);
        if(generation!=searchGeneration_||chosen_.size()>=pluginMaxRunning||!searchRouted(id))return false;
        const auto current=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& status){return status.id==id;});
        if(current==status_.end()||current->state!=PluginState::running||!current->search||
            current->search->generation!=generation||
            std::none_of(current->search->results.begin(),current->search->results.end(),
                [&](const PluginSearchResult& found){return found.id==result;}))return false;
        chosen_.push_back({id,result,generation});
        choseAt_[id]=clock_();
        panelDirty_=true;
    }
    if(wake_)SetEvent(wake_);
    return true;
}
void PluginManager::stop(std::wstring id) {
    {
        std::lock_guard lock(mutex_);
        if(std::find(stop_.begin(),stop_.end(),id)==stop_.end()&&stop_.size()<pluginMaxStandby)
            stop_.push_back(std::move(id));
    }
    if(wake_)SetEvent(wake_);
}
void PluginManager::setMonitoring(bool on) {
    {
        std::lock_guard lock(mutex_);
        if(monitoring_==on)return;
        monitoring_=on;
        monitoringDirty_=true;
    }
    if(wake_)SetEvent(wake_);
}
std::vector<PluginUsage> PluginManager::usage() const {
    std::lock_guard lock(mutex_);
    std::vector<PluginUsage> result;
    const auto now=GetTickCount64();
    for(const auto& status:status_){
        PluginUsage usage;
        const auto found=records_.find(status.id);
        if(found!=records_.end())usage=found->second.usage;
        usage.id=status.id;
        usage.running=status.state==PluginState::running;
        if(!usage.running){
            usage.cpuPercent=0;
            usage.memory=0;
            usage.processes=0;
            usage.busy=false;
        }else if(found!=records_.end()&&found->second.startedAt)usage.uptimeMs=now-found->second.startedAt;
        result.push_back(std::move(usage));
    }
    return result;
}
std::vector<PluginStatus> PluginManager::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}
void PluginManager::publish(const PluginStatus& status) {
    std::lock_guard lock(mutex_);
    publishLocked(status);
}
void PluginManager::publishStopped(PluginStatus& status,bool ran) {
    std::lock_guard lock(mutex_);
    // Replaced meanwhile: it is neither counted nor started again.
    if(std::none_of(status_.begin(),status_.end(),
        [&](const PluginStatus& current){return current.generation==status.generation;}))return;
    auto& record=records_[status.id];
    record.usage.lastFailure=status.error;
    if(limits_.restart&&!quit_){
        const auto now=clock_();
        const auto decision=record.restarts.stopped(status.code,ran,now);
        if(decision.delayMs){
            status.state=PluginState::recovering;
            status.restartDelayMs=*decision.delayMs;
            status.restartAt=now+*decision.delayMs;
        }
        status.restartLimited=decision.limited;
    }
    publishLocked(status);
}
void PluginManager::publishLocked(const PluginStatus& status) {
    const auto at=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& current){
        return current.generation==status.generation;
    });
    if(at==status_.end())return; // Replaced meanwhile: nothing of it is left to say.
    auto next=status;
    // Whatever keeps the plugin from running also ends what was waiting for it.
    if(next.state==PluginState::failed||next.state==PluginState::recovering)for(auto& [key,run]:actions_)
        if(key.first==next.id&&run.state==PluginQuickActionState::running)
            run={PluginQuickActionState::failed,next.state==PluginState::failed?L"停止しました":
                L"停止しました。まもなく再開します",false};
    if(*at!=next){
        // The saved view is only for input before the first drawing on return. A failed process
        // cannot use it again. A drawing already in flight when the widget left is not a return.
        if(!leftWidgets_.empty()&&(next.state!=PluginState::running||at->widgets!=next.widgets)){
            std::erase_if(leftWidgets_,[&](const LeftWidget& left){
                if(left.generation!=next.generation)return false;
                if(next.state!=PluginState::running)return true;
                return std::any_of(next.widgets.begin(),next.widgets.end(),[&](const PluginWidgetState& state){
                    return state.id==left.widget&&state.view;
                })&&std::any_of(widgets_.begin(),widgets_.end(),[&](const PluginWidgetRequest& request){
                    return request.plugin==left.plugin&&request.widget==left.widget;
                });
            });
        }
        *at=std::move(next);
        if(changed_)changed_();
    }
}
void PluginManager::run() {
    std::optional<WorkerApartment> apartment;
    try{apartment.emplace();}
    catch(...){
        // setEnabled can arrive on either side of apartment initialization.
        std::lock_guard lock(mutex_);
        startupFailed_=true;
        if(wanted_){
            startupFailedLocked(std::move(*wanted_));
            wanted_.reset();
        }
        return;
    }
    std::vector<std::unique_ptr<Owner>> owners;
    owners.reserve(pluginMaxRunning);
    uint64_t generation=0;
    // What the manifest of each enabled plugin says it can be needed for, as it was when last looked at.
    struct Known {
        uint64_t generation{};
        bool topbar{},panel{},search{},onDemand{};
        std::vector<std::wstring> widgets;
        bool needed{};                     // In the last round.
        std::optional<ULONGLONG> neededAt; // When it last was.
    };
    std::map<std::wstring,Known> known;
    DWORD restWait=INFINITE; // Until one that runs unused is to be ended.
    while(!quit_){
        // Without one that is waiting to be started again or to be ended, only a signal wakes this.
        DWORD wait=restWait;
        {
            std::lock_guard lock(mutex_);
            for(const auto& status:status_)if(status.state==PluginState::recovering){
                const auto now=clock_();
                wait=std::min(wait,status.restartAt>now?static_cast<DWORD>(status.restartAt-now):0);
            }
        }
        const auto woken=WaitForSingleObject(wake_,wait);
        if((woken!=WAIT_OBJECT_0&&woken!=WAIT_TIMEOUT)||quit_)break;
        std::vector<Press> buttons;
        std::vector<PluginStatus> snapshot;
        std::vector<std::wstring> reload;
        bool themeChanged=false,panelChanged=false,monitoringChanged=false,eventsChanged=false;
        {
            std::lock_guard lock(mutex_);
            const bool again=std::exchange(retry_,false);
            auto restart=std::exchange(restart_,{});
            const auto stopping=std::exchange(stop_,{});
            // What the user asks for starts the count of automatic restarts over. A stopped one can only come back
            // through one of these, so stopping needs nothing of its own.
            for(const auto& id:restart)
                if(const auto record=records_.find(id);record!=records_.end())record->second.restarts.reset();
            if(again)for(const auto& status:status_)
                if(status.state==PluginState::failed||status.state==PluginState::recovering)
                    records_[status.id].restarts.reset();
            // A wait that is over takes the same way as a restart by the user, without counting anew. It is looked
            // at after what the user asked, which therefore wins when both come at once.
            for(const auto& status:status_)
                if(status.state==PluginState::recovering&&clock_()>=status.restartAt)restart.push_back(status.id);
            if(wanted_||again||!restart.empty()||!stopping.empty()){
                std::vector<PluginStatus> next;
                std::vector<std::wstring> ids;
                if(wanted_){ids=std::move(*wanted_);wanted_.reset();}
                else for(const auto& status:status_)ids.push_back(status.id);
                for(auto& id:ids){
                    if(std::any_of(next.begin(),next.end(),[&](const PluginStatus& p){return p.id==id;}))continue;
                    auto old=std::find_if(status_.begin(),status_.end(),[&](const PluginStatus& p){return p.id==id;});
                    // A new generation without a worker: the running one is told to stop.
                    if(std::find(stopping.begin(),stopping.end(),id)!=stopping.end()&&next.size()<pluginMaxStandby){
                        std::erase_if(widgetInputs_,[&](const WidgetInput& waiting){return waiting.plugin==id;});
                        if(panel_&&panel_->plugin==id)inputs_.clear();
                        std::erase_if(leftInputs_,[&](const LeftInput& waiting){return waiting.plugin==id;});
                        PluginStatus stopped;
                        stopped.id=std::move(id);
                        if(old!=status_.end())stopped.name=old->name;
                        stopped.generation=++generation;
                        stopped.state=PluginState::failed;
                        stopped.error=L"停止中です。「再起動」で再開します。";
                        stopped.phase=pluginStoppedPhase;
                        if(old!=status_.end())stopped.actions=old->actions;
                        std::erase_if(actions_,[&](const auto& each){return each.first.first==stopped.id;});
                        next.push_back(std::move(stopped));
                        continue;
                    }
                    if(old!=status_.end()&&
                        !(again&&(old->state==PluginState::failed||old->state==PluginState::recovering))&&
                        std::find(restart.begin(),restart.end(),id)==restart.end()){
                        next.push_back(*old);
                    }else{
                        if(panel_&&panel_->plugin==id)inputs_.clear(); // They were for the previous process.
                        std::erase_if(leftInputs_,[&](const LeftInput& waiting){return waiting.plugin==id;});
                        std::erase_if(widgetInputs_,[&](const WidgetInput& waiting){return waiting.plugin==id;});
                        std::erase_if(chosen_,[&](const Chosen& waiting){return waiting.plugin==id;});
                        std::erase_if(actions_,[&](const auto& each){return each.first.first==id;});
                        PluginStatus added;
                        added.id=std::move(id);
                        added.generation=++generation;
                        if(next.size()>=pluginMaxStandby){
                            added.state=PluginState::failed;
                            added.error=L"too many plugins are turned on";
                            added.code=PluginError::capacity;
                            added.hold=PluginHold::tooMany;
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
                std::erase_if(leftInputs_,[&](const LeftInput& waiting){
                    return std::none_of(next.begin(),next.end(),[&](const PluginStatus& p){return p.id==waiting.plugin;});
                });
                // The view kept of a widget that left goes with its plugin: it can hold what the user plays or reads.
                std::erase_if(leftWidgets_,[&](const LeftWidget& left){
                    return std::none_of(next.begin(),next.end(),[&](const PluginStatus& p){return p.generation==left.generation;});
                });
                // Turned off and on again is counted from zero too.
                for(auto& [id,record]:records_)
                    if(std::none_of(next.begin(),next.end(),[&](const PluginStatus& p){return p.id==id;}))
                        record.restarts.reset();
                // What an action said goes with the plugin it belonged to.
                std::erase_if(actions_,[&](const auto& each){
                    return std::none_of(next.begin(),next.end(),
                        [&](const PluginStatus& p){return p.id==each.first.first;});
                });
                if(next!=status_){
                    status_=std::move(next);
                    if(changed_)changed_();
                }
            }
            snapshot=status_;
            buttons.swap(pressed_);
            reload.swap(reloadSettings_);
            themeChanged=std::exchange(themeDirty_,false);
            eventsChanged=std::exchange(eventsDirty_,false);
            panelChanged=std::exchange(panelDirty_,false);
            monitoringChanged=std::exchange(monitoringDirty_,false);
        }
        std::erase_if(owners,[](const auto& owner){return owner->done.load();});
        const auto stopReplaced=[&]{
            const auto deadline=GetTickCount64()+limits_.stopMs;
            for(auto& owner:owners){
                if(std::none_of(snapshot.begin(),snapshot.end(),[&](const PluginStatus& status){
                    return status.generation==owner->generation;
                }))owner->stop(deadline);
            }
        };
        stopReplaced();
        const auto runs=[&](const PluginStatus& status){
            return std::any_of(owners.begin(),owners.end(),[&](const auto& owner){
                return owner->generation==status.generation&&!owner->cancel.stop_requested()&&!owner->done;
            });
        };
        std::optional<std::vector<PluginManifestResult>> found; // Read at most once a round, and only when needed.
        // The manifest of a plugin that is to be started or to wait. Null once it was published why it cannot.
        const auto look=[&](PluginStatus& status)->const PluginManifest* {
            if(!found)found=discoverPlugins(root_);
            const auto entry=std::find_if(found->begin(),found->end(),[&](const PluginManifestResult& candidate){
                return candidate.manifest&&candidate.manifest->id==status.id;
            });
            std::wstring unmet,problem;
            if(entry!=found->end())unmet=pluginUnmetRequirement(*entry->manifest,host_);
            const bool unsupported=entry!=found->end()&&(!unmet.empty()||!pluginRunnable(*entry->manifest,host_));
            if(entry==found->end())problem=L"the plugin was not found in the plugins folder";
            else if(!unmet.empty())problem=unmet; // Says more than the missing topbar would.
            else if(unsupported)problem=L"this app has nowhere to show the plugin";
            if(!problem.empty()){
                status.state=PluginState::failed;
                status.error=problem;
                status.code=entry==found->end()?PluginError::manifest:PluginError::unsupported;
                status.hold=entry==found->end()?PluginHold::missing:PluginHold::none;
                status.phase=L"validate";
                publish(status);
                return nullptr;
            }
            const auto& manifest=*entry->manifest;
            const auto shows=[&](std::wstring_view feature){ // What the host has no use for is no need.
                return std::find(host_.features.begin(),host_.features.end(),feature)!=host_.features.end();
            };
            auto& facts=known[status.id];
            facts.generation=status.generation;
            facts.topbar=manifest.offers(L"topbar");
            facts.panel=manifest.offers(L"panel");
            facts.search=manifest.offers(L"search")&&manifest.has(L"launcher:query")&&shows(L"search");
            facts.onDemand=manifest.onDemand();
            facts.widgets.clear();
            if(shows(L"widget"))for(const auto& widget:manifest.widgets)facts.widgets.push_back(widget.id);
            return &manifest;
        };
        for(auto& status:snapshot){
            if(quit_)break;
            if(status.state!=PluginState::starting||runs(status))continue;
            const auto facts=known.find(status.id);
            if(facts==known.end()||facts->second.generation!=status.generation)look(status);
        }
        // Who gets a process now. Decided in one go, so that nothing asked for meanwhile is overlooked: it wakes this
        // once more.
        std::vector<PluginStatus> resting; // To be listed as waiting, once their approval has been looked at.
        std::vector<uint64_t> starting;
        restWait=INFINITE;
        {
            std::lock_guard lock(mutex_);
            const auto now=clock_();
            const auto within=[&](uint64_t left){
                restWait=std::min(restWait,static_cast<DWORD>(std::min<uint64_t>(left,INFINITE-1)));
            };
            const auto gone=[&](const auto& each){
                return std::none_of(status_.begin(),status_.end(),[&](const PluginStatus& status){return status.id==each.first;});
            };
            std::erase_if(known,gone);
            std::erase_if(touched_,gone);
            std::erase_if(choseAt_,gone);
            std::vector<PluginDemand> demands;
            for(const auto& status:status_){
                PluginDemand demand;
                demand.id=status.id;
                const bool failed=status.state==PluginState::failed||status.state==PluginState::recovering;
                demand.manuallyStopped=failed&&status.phase==pluginStoppedPhase;
                const auto at=known.find(status.id);
                demand.failedLimited=failed||at==known.end(); // One that recovers comes back through its own wait.
                if(!demand.failedLimited){
                    auto& facts=at->second;
                    demand.running=runs(status);
                    demand.sceneSuspended=sceneSuspended_;
                    demand.hasTopbar=facts.topbar;
                    demand.panelOpen=facts.panel&&panel_&&panel_->plugin==status.id;
                    demand.visibleWidget=std::any_of(widgets_.begin(),widgets_.end(),[&](const PluginWidgetRequest& request){
                        return request.plugin==status.id&&
                            std::find(facts.widgets.begin(),facts.widgets.end(),request.widget)!=facts.widgets.end();
                    });
                    if(facts.search&&!searchQuery_.empty()&&searchRouted(status.id)){
                        const auto held=queryStopped_.find(status.id);
                        demand.routedSearch=(held==queryStopped_.end()||searchGeneration_>held->second)&&
                            std::find(stops_.begin(),stops_.end(),pluginStopKey(status.id,L"launcher:query"))==stops_.end();
                    }
                    demand.actionActive=std::any_of(actions_.begin(),actions_.end(),[&](const auto& each){
                        return each.first.first==status.id&&each.second.state==PluginQuickActionState::running;
                    })||std::any_of(chosen_.begin(),chosen_.end(),[&](const Chosen& each){return each.plugin==status.id;});
                    // A choice is not answered: it is given as long as a quick action may take.
                    if(const auto chose=choseAt_.find(status.id);demand.running&&chose!=choseAt_.end())
                        if(const auto left=pluginIdleLeft(chose->second,now,limits_.actionMs)){
                            demand.actionActive=true;
                            within(left);
                        }
                    const auto given=touched_.find(status.id);
                    demand.hasUnsavedInput=given!=touched_.end()&&given->second==status.generation;
                    const bool needed=pluginDemanded(demand);
                    if(needed||facts.needed)facts.neededAt=now;
                    facts.needed=needed;
                    demand.lastNeededMs=facts.neededAt;
                }
                demands.push_back(std::move(demand));
            }
            const auto decisions=evaluatePluginDemand(demands,now,{pluginMaxRunning,pluginMaxStandby,idleMs_});
            bool changed=false,refused=false;
            for(size_t at=0;at<status_.size();++at){
                auto& status=status_[at];
                const auto& demand=demands[at];
                const auto decision=decisions[at];
                if(decision==DemandDecision::stayStopped)continue;
                if(decision==DemandDecision::run){
                    if(demand.running){
                        if(!pluginDemanded(demand)&&!demand.hasUnsavedInput&&demand.lastNeededMs)
                            within(pluginIdleLeft(*demand.lastNeededMs,now,idleMs_));
                        continue;
                    }
                    if(status.state==PluginState::idle){
                        status.state=PluginState::starting;
                        status.hold=PluginHold::none;
                        status.error.clear();
                        changed=true;
                    }
                    starting.push_back(status.generation);
                    continue;
                }
                auto next=status;
                next.hold=decision==DemandDecision::holdBudget?PluginHold::budget:
                    decision==DemandDecision::suspendScene?PluginHold::scene:PluginHold::none;
                next.error=describePluginWait(next.hold);
                if(next.hold==PluginHold::budget)for(auto& [key,run]:actions_)
                    if(key.first==status.id&&run.state==PluginQuickActionState::running){
                        // Not left waiting: it would run at a time the user does not expect.
                        run={PluginQuickActionState::failed,L"ほかのプラグインが使用中のため、実行できませんでした",false};
                        changed=refused=true;
                    }
                if(demand.running){
                    // As for a restart, a new generation: what the old process still says is of no use, and it is told
                    // to end below.
                    PluginStatus rested;
                    rested.id=status.id;
                    rested.name=status.name;
                    rested.actions=status.actions;
                    rested.hold=next.hold;
                    rested.error=next.error;
                    rested.generation=++generation;
                    rested.state=status.state==PluginState::running?PluginState::idle:PluginState::starting;
                    std::erase_if(leftWidgets_,[&](const LeftWidget& left){return left.generation==status.generation;});
                    known[status.id].generation=rested.generation;
                    next=std::move(rested);
                }
                if(next.state==PluginState::starting)resting.push_back(next); // Not known to be approved yet.
                if(demand.running||next.state==PluginState::idle){
                    changed=changed||status!=next;
                    status=std::move(next);
                }
            }
            if(changed&&changed_)changed_();
            if(refused)SetEvent(wake_); // Nothing needs that one any more.
            snapshot=status_;
        }
        stopReplaced();
        for(auto& owner:owners){
            const bool settings=std::find(reload.begin(),reload.end(),owner->id)!=reload.end();
            if(settings)owner->settingsDirty=true;
            if(settings||themeChanged||panelChanged||monitoringChanged||eventsChanged)SetEvent(owner->command);
        }
        for(auto& button:buttons){
            for(auto& owner:owners)
                if(!owner->cancel.stop_requested()&&owner->generation==button.generation)
                    owner->press(std::move(button.button));
        }
        for(auto& status:resting){
            if(quit_)break;
            const auto* manifest=look(status);
            if(!manifest)continue;
            // Nothing runs until it is needed. What is listed has to be approved already.
            if(profile_.empty()||pluginApproved(profile_,*manifest,PluginEntryFile(manifest->entry).sha256())){
                status.state=PluginState::idle;
                status.name=manifest->name;
                status.actions=declaredActions(*manifest);
            }else{
                status.state=PluginState::failed;
                status.error=L"再承認が必要です。オフにしてからオンにしてください。";
                status.hold=PluginHold::approval;
                status.code=PluginError::manifest;
                status.phase=L"validate";
            }
            publish(status);
        }
        for(auto& status:snapshot){
            if(quit_||owners.size()>=pluginMaxRunning)break; // The end of one of them wakes this.
            if(std::find(starting.begin(),starting.end(),status.generation)==starting.end())continue;
            if(status.state!=PluginState::starting||std::any_of(owners.begin(),owners.end(),[&](const auto& owner){
                return owner->id==status.id;
            }))continue;
            const auto* manifest=look(status);
            if(!manifest)continue;
            auto owner=std::make_unique<Owner>();
            if(!owner->command||!owner->arrival){
                status.state=PluginState::failed;
                status.error=L"the plugin could not be watched";
                status.code=PluginError::launch;
                status.phase=L"validate";
                publish(status);
                continue;
            }
            owner->id=status.id;
            owner->generation=status.generation;
            auto& slot=*owner;
            try{
                auto execute=[this,&slot,manifest=*manifest](PluginStatus status) mutable {
                    const WorkerApartment workerApartment;
                    const auto fresh=loadPluginManifest(manifest.folder);
                    const bool usable=fresh.manifest&&fresh.manifest->id==status.id&&pluginRunnable(*fresh.manifest,host_);
                    std::optional<PluginEntryFile> entry; // Held from the check until the program has started.
                    if(usable&&!profile_.empty())entry.emplace(fresh.manifest->entry);
                    if(!usable||!pluginApproved(profile_,*fresh.manifest,entry?entry->sha256():std::wstring{})){
                        status.error=usable?L"再承認が必要です。オフにしてからオンにしてください。":
                            L"the manifest changed; verify the plugin and enable it again";
                        status.hold=usable?PluginHold::approval:PluginHold::changed;
                        status.state=PluginState::failed;
                        status.code=PluginError::manifest;
                        status.phase=L"validate";
                        publish(status);
                    }else{
                        manifest=*fresh.manifest;
                        status.name=manifest.name;
                        status.actions=declaredActions(manifest);
                        // None without a profile, which only the tests leave out. The path holds the name of the user, so
                        // no line about it gives it.
                        const auto data=pluginDataFolder(profile_,status.id);
                        if(data.empty()&&!profile_.empty()&&logged_){
                            std::lock_guard lock(logMutex_);
                            logged_(status.id,L"its data folder is a junction or a link, so none is given to it");
                        }
                        PluginProcess process(manifest,limits_,slot.cancel.get_token(),host_,data);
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
                        bool ran=false; // It has been shown as running, so that it did not just fail to start.
                        const auto showRunning=[&]{
                            ran=true;
                            status.state=PluginState::running;
                            publish(status);
                        };
                        std::optional<PluginTheme> previousTheme;
                        std::optional<std::vector<PluginValue>> previousValues;
                        // What it is sent now, and, while it runs, what is kept for it because of that.
                        PluginTold told;
                        struct Listening {
                            PluginManager& manager;
                            PluginTold counted{};
                            void follow(const PluginTold& next) { // With mutex_ held.
                                const auto move=[](unsigned& listeners,bool before,bool now){listeners=listeners-before+now;};
                                move(manager.weatherListeners_,counted.weather,next.weather);
                                move(manager.mediaListeners_,counted.media,next.media);
                                move(manager.windowListeners_,counted.window,next.window);
                                move(manager.systemListeners_,counted.power||counted.display,next.power||next.display);
                                move(manager.networkListeners_,counted.network,next.network);
                                move(manager.appListeners_,counted.apps,next.apps);
                                counted=next;
                                if(!manager.networkListeners_)manager.network_.reset();
                                if(!manager.appListeners_)manager.apps_.reset();
                                if(!manager.windowListeners_)manager.foreground_.reset(); // Not kept unused.
                            }
                            ~Listening() {
                                std::lock_guard lock(manager.mutex_);
                                follow({});
                            }
                        };
                        Listening* listening=nullptr; // Set while the process runs.
                        std::optional<PluginMedia> previousMedia;
                        std::optional<std::wstring> previousApp;
                        ULONGLONG mediaSent=0,appSent=0,eventDue=0;
                        std::optional<PluginPower> previousPower;
                        std::optional<PluginDisplay> previousDisplay;
                        ULONGLONG powerSent=0,displaySent=0;
                        std::optional<PluginNetwork> previousNetwork;
                        std::optional<std::vector<std::wstring>> previousApps;
                        ULONGLONG networkSent=0,appsSent=0;
                        std::optional<PluginWeather> previousWeather;
                        ULONGLONG weatherSent=0;
                        // How often each kind had been allowed again when it was last looked at, in the order below.
                        std::array<uint64_t,8> allowedSeen{};
                        // Each at most once in eventMs, always ending at the newest. A redraw is left to the plugin.
                        const auto deliver=[&](const wchar_t* name,const auto& latest,auto& previous,ULONGLONG& sent,
                            const auto& body){
                            if(!latest||latest==previous)return;
                            const auto tick=GetTickCount64();
                            if(!sent||tick>=sent+eventMs){
                                sent=tick;
                                if(process.sendEvent(name,body(*latest))){previous=latest;return;}
                            }
                            eventDue=eventDue?std::min(eventDue,sent+eventMs):sent+eventMs;
                        };
                        const auto states=[&](bool readSettings){
                            bool updated=false,recounted=false;
                            eventDue=0;
                            std::vector<std::wstring> stopped;
                            std::optional<PluginTheme> theme;
                            std::optional<PluginMedia> media;
                            std::optional<std::wstring> app;
                            std::optional<PluginPower> power;
                            std::optional<PluginDisplay> display;
                            std::optional<PluginNetwork> network;
                            std::optional<std::vector<std::wstring>> apps;
                            std::optional<PluginWeather> weather;
                            { // In one go, so that nothing newer than a stop is read with what was allowed before it.
                                std::lock_guard lock(mutex_);
                                stopped=pluginStoppedPermissions(stops_,manifest.id);
                                // A text that is for others is held back in the same way, from the queue as well.
                                if(!searchRouted(manifest.id))stopped.push_back(L"launcher:query");
                                const auto next=pluginTold(manifest,stopped);
                                recounted=listening&&next!=told;
                                told=next;
                                if(listening)listening->follow(told);
                                // Allowed again since the last pass, also when the stop was never seen here: what
                                // was sent before is forgotten, and what is there now goes once, changed or not.
                                size_t kind=0;
                                const auto again=[&](const wchar_t* permission,auto& previous){
                                    const auto found=allowedAgain_.find(pluginStopKey(manifest.id,permission));
                                    const auto count=found==allowedAgain_.end()?0:found->second;
                                    if(std::exchange(allowedSeen[kind++],count)!=count)previous.reset();
                                };
                                if(!allowedAgain_.empty()){
                                    again(L"events:theme",previousTheme);
                                    again(L"events:media",previousMedia);
                                    again(L"events:window",previousApp);
                                    again(L"events:power",previousPower);
                                    again(L"events:display",previousDisplay);
                                    again(L"events:network",previousNetwork);
                                    again(L"events:apps",previousApps);
                                    again(L"events:weather",previousWeather);
                                }
                                if(told.theme)theme=theme_;
                                if(told.media)media=media_;
                                if(told.window)app=foreground_;
                                if(told.power)power=power_;
                                if(told.display)display=display_;
                                if(told.network)network=network_;
                                if(told.apps)apps=apps_;
                                if(told.weather)weather=weather_;
                                // The app starts or ends what it reads and watches by who is listening.
                                if(recounted&&changed_)changed_();
                            }
                            process.withhold(std::move(stopped));
                            deliver(L"media.changed",media,previousMedia,mediaSent,pluginMediaEvent);
                            deliver(L"window.foreground",app,previousApp,appSent,pluginForegroundEvent);
                            deliver(L"power.changed",power,previousPower,powerSent,pluginPowerEvent);
                            deliver(L"display.changed",display,previousDisplay,displaySent,pluginDisplayEvent);
                            deliver(L"network.changed",network,previousNetwork,networkSent,pluginNetworkEvent);
                            deliver(L"apps.changed",apps,previousApps,appsSent,pluginAppsEvent);
                            deliver(L"weather.changed",weather,previousWeather,weatherSent,pluginWeatherEvent);
                            if(readSettings&&manifest.settings){
                                const auto values=loadPluginValues(profile_,manifest);
                                if(previousValues!=values.values){
                                    updated=process.sendEvent(L"settings.changed",pluginValuesEvent(manifest,values));
                                    previousValues=values.values;
                                }
                            }
                            if(theme&&theme!=previousTheme){
                                updated=process.sendEvent(L"theme.changed",pluginThemeEvent(*theme))||updated;
                                previousTheme=theme;
                            }
                            return updated;
                        };
                        const bool started=process.start();
                        entry.reset();
                        if(started&&limits_.cpuPercent&&!process.cpuLimited()&&logged_){
                            std::lock_guard lock(logMutex_);
                            logged_(status.id,L"Windows did not accept the CPU limit");
                        }
                        if(started&&!process.uiRestrictions()&&logged_){
                            std::lock_guard lock(logMutex_);
                            logged_(status.id,L"Windows did not accept the UI limits");
                        }
                        // A matter of this Windows, not of the plugin: said once.
                        if(started&&process.mitigationsRefused()&&logged_&&!mitigationsNoted_.exchange(true)){
                            std::lock_guard lock(logMutex_);
                            logged_(status.id,L"Windows did not accept the process protections; plugins run without them");
                        }
                        // Measured only while asked for.
                        ULONGLONG sampled=0;
                        uint64_t sampledCpu=0;
                        uint32_t sampledInvalidations=0;
                        PluginLoadWatch load(PluginLoadWatch::threshold(
                            process.cpuLimited()?limits_.cpuPercent:0,std::thread::hardware_concurrency()));
                        const auto measure=[&](ULONGLONG now){
                            const auto resources=process.resources();
                            if(!resources)return;
                            const auto& traffic=process.traffic();
                            double cpu=0,asked=0;
                            const bool compared=sampled&&now>sampled;
                            if(compared){
                                const double seconds=static_cast<double>(now-sampled)/1000;
                                cpu=static_cast<double>(resources->cpuTime-sampledCpu)/(seconds*1e7)*100;
                                asked=(traffic.invalidations-sampledInvalidations)/seconds;
                            }
                            const bool busy=compared&&load.sample(cpu,asked);
                            sampled=now;
                            sampledCpu=resources->cpuTime;
                            sampledInvalidations=traffic.invalidations;
                            std::lock_guard lock(mutex_);
                            auto& record=records_[status.id];
                            auto& usage=record.usage;
                            usage.cpuPercent=cpu;
                            usage.memory=resources->memory;
                            usage.processes=resources->processes;
                            usage.averageMicroseconds=traffic.responses.average();
                            usage.p95Microseconds=traffic.responses.percentile95();
                            usage.messages=record.messagesBefore+traffic.sent+traffic.received;
                            usage.busy=busy;
                        };
                        if(started){
                            // While this runs, the newest media and foreground are kept for it.
                            Listening listeners{*this};
                            {
                                std::lock_guard lock(mutex_);
                                auto& record=records_[status.id];
                                ++record.usage.starts;
                                record.startedAt=GetTickCount64();
                                told=pluginTold(manifest,pluginStoppedPermissions(stops_,manifest.id));
                                listeners.follow(told);
                            }
                            listening=&listeners;
                            if(!slot.cancel.stop_requested())states(true);
                            status.pid=process.processId();
                            const bool topbar=manifest.offers(L"topbar");
                            // A host without widgets is asked nothing about them.
                            const bool showsWidgets=!manifest.widgets.empty()&&
                                std::find(host_.features.begin(),host_.features.end(),L"widget")!=host_.features.end();
                            bool stale=true,arrived=false,panelStale=false;
                            struct ShownWidget {
                                std::wstring id;
                                std::vector<PluginValue> values;
                                std::optional<WidgetRoom> room;
                                std::wstring style;
                                std::shared_ptr<const ViewNode> view;
                                uint64_t delivered{},reflected{};
                                ULONGLONG rendered{}; // The turn its last drawing took (widgetTurn).
                                ULONGLONG drawn{}; // When it was last drawn.
                                bool stale{true};
                                ULONGLONG used{}; // When the user last did something that changes what it shows.
                                ULONGLONG soon{}; // Until when it may be drawn before its turn.
                            };
                            // Candidates go only to a plugin that declares it receives what is typed.
                            const bool searches=manifest.offers(L"search")&&manifest.has(L"launcher:query")&&
                                std::find(host_.features.begin(),host_.features.end(),L"search")!=host_.features.end();
                            // The launcher query last seen and last asked about, and whether an answer is out.
                            uint64_t searchSeen=0,searchAsked=0;
                            bool searching=false;
                            std::vector<ShownWidget> widgets; // Those on screen.
                            uint64_t tracked=0; // The changes of the track that have been taken in.
                            const auto redrawWidgets=[&]{for(auto& widget:widgets)widget.stale=true;};
                            if(!topbar)showRunning();
                            ULONGLONG rendered=0,drained=0,panelRendered=0,sliderSent=0;
                            uint64_t opened=0,delivered=0; // The open request and the input last passed on.
                            std::wstring openedPanel;        // Empty while closed.
                            while(!slot.cancel.stop_requested()){
                                const auto now=GetTickCount64();
                                if(states(slot.settingsDirty.exchange(false))){
                                    stale=panelStale=true;
                                    redrawWidgets();
                                    for(auto& widget:widgets)widget.used=now; // The settings or the theme.
                                }
                                if(!process.running()||!process.connected()||!process.error().empty())break;
                                bool monitored=false;
                                {
                                    std::lock_guard lock(mutex_);
                                    monitored=monitoring_;
                                }
                                if(!monitored)sampled=0;
                                else if(!sampled||now>=sampled+sampleMs)measure(now);
                                if(stale&&topbar&&(!rendered||now>=rendered+renderMs)){
                                    rendered=now;
                                    stale=false;
                                    auto items=process.render(L"topbar");
                                    if(!items)break;
                                    if(slot.cancel.stop_requested())break;
                                    if(!manifest.offers(L"panel"))for(auto& item:*items)item.panel.clear();
                                    status.items=std::move(*items);
                                    showRunning();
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
                                if(!manifest.quickActions.empty()){
                                    std::vector<std::wstring> due;
                                    // Once replaced, what is pressed is for the next process and what this one
                                    // says is of no use. Called with mutex_ held.
                                    const auto current=[&]{
                                        return std::any_of(status_.begin(),status_.end(),
                                            [&](const PluginStatus& each){return each.generation==status.generation;});
                                    };
                                    {
                                        std::lock_guard lock(mutex_);
                                        if(current())for(auto& [key,run]:actions_)if(key.first==status.id&&run.queued){
                                            run.queued=false;
                                            due.push_back(key.second);
                                        }
                                    }
                                    for(const auto& used:due){
                                        const auto outcome=process.runQuickAction(used);
                                        // Ended with it: the failure below says so for everything waiting.
                                        if(!outcome&&(!process.error().empty()||!process.connected()))break;
                                        const auto result=outcome.value_or(PluginActionResult{});
                                        std::lock_guard lock(mutex_);
                                        if(!current())break;
                                        actions_[{status.id,used}]={result.done?PluginQuickActionState::ready:
                                            PluginQuickActionState::failed,!result.message.empty()?result.message:
                                            result.done?L"実行しました":L"実行できませんでした",false};
                                        // One that is there only for its actions is told to save what it keeps.
                                        if(!manifest.onDemand())touched_[status.id]=status.generation;
                                        if(changed_)changed_();
                                        SetEvent(wake_); // It may be unused from now on.
                                    }
                                    if(!process.error().empty())break;
                                }
                                bool sliderWaiting=false,saving=false;
                                // When a widget that is to be drawn again is due, seen at a time.
                                const auto redrawAt=[&](const ShownWidget& widget,ULONGLONG at)->ULONGLONG{
                                    return widgetDue(saving,at,widget.rendered,widget.drawn,widget.used,widget.soon,
                                        widgetRenderMs,limits_.widgetSavingMs);
                                };
                                if(manifest.offers(L"panel")){
                                    std::optional<PanelRequest> wanted;
                                    {
                                        std::lock_guard lock(mutex_);
                                        if(panel_&&panel_->plugin==status.id)wanted=panel_;
                                    }
                                    if((wanted?wanted->sequence:0)!=opened){
                                        std::vector<PluginPanelInput> left;
                                        {
                                            std::lock_guard lock(mutex_);
                                            for(auto& waiting:leftInputs_)
                                                if(waiting.plugin==status.id&&waiting.panel==openedPanel)
                                                    left.push_back(std::move(waiting.input));
                                            std::erase_if(leftInputs_,[&](const LeftInput& waiting){return waiting.plugin==status.id;});
                                        }
                                        for(const auto& input:left)process.sendPanelInput(openedPanel,input);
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
                                if(showsWidgets){
                                    std::vector<PluginWidgetRequest> wanted;
                                    uint64_t track=0;
                                    {
                                        std::lock_guard lock(mutex_);
                                        saving=widgetSaving_;
                                        track=tracks_;
                                        for(const auto& request:widgets_)
                                            if(request.plugin==status.id)wanted.push_back(request);
                                    }
                                    std::vector<ShownWidget> next;
                                    for(auto& request:wanted){
                                        if(!manifest.widget(request.widget))continue;
                                        const auto old=std::find_if(widgets.begin(),widgets.end(),
                                            [&](const ShownWidget& widget){return widget.id==request.widget;});
                                        if(old==widgets.end()){
                                            process.sendWidgetState(request.widget,true);
                                            next.push_back({std::move(request.widget),std::move(request.values),request.room,std::move(request.style)});
                                            // A plugin draws what it has and, a moment later, what it has read
                                            // since it came back: that drawing is not held back while saving.
                                            next.back().used=now;
                                            continue;
                                        }
                                        if(old->values!=request.values||old->room!=request.room||old->style!=request.style){
                                            old->values=std::move(request.values);
                                            old->room=request.room;
                                            old->style=std::move(request.style);
                                            old->stale=true;
                                            old->used=now;
                                        }
                                        next.push_back(std::move(*old));
                                        widgets.erase(old);
                                    }
                                    for(const auto& gone:widgets)process.sendWidgetState(gone.id,false);
                                    widgets=std::move(next);
                                    if(track!=tracked){
                                        tracked=track;
                                        for(auto& widget:widgets)
                                            if(widget.view&&showsArt(*widget.view))widget.soon=now+widgetRenderMs;
                                    }
                                    std::vector<WidgetInput> used;
                                    {
                                        std::lock_guard lock(mutex_);
                                        for(auto at=widgetInputs_.begin();at!=widgetInputs_.end();){
                                            // One for a widget asked for after the list above was read waits.
                                            if(at->plugin!=status.id||std::none_of(widgets.begin(),widgets.end(),
                                                [&](const ShownWidget& each){return each.id==at->widget;})){++at;continue;}
                                            if(at->input.number){
                                                if(sliderSent&&now<sliderSent+sliderMs){sliderWaiting=true;break;}
                                                sliderSent=now;
                                            }
                                            used.push_back(std::move(*at));
                                            at=widgetInputs_.erase(at);
                                        }
                                    }
                                    for(const auto& sent:used){
                                        const auto widget=std::find_if(widgets.begin(),widgets.end(),
                                            [&](const ShownWidget& each){return each.id==sent.widget;});
                                        if(widget==widgets.end()||!process.sendWidgetInput(widget->id,sent.input))continue;
                                        widget->delivered=sent.sequence;
                                        widget->rendered=0; // The redraw the plugin asks for is not held back.
                                        widget->used=now;
                                    }
                                    bool failed=false;
                                    for(auto& widget:widgets){
                                        if(!widget.stale||now<redrawAt(widget,now))continue;
                                        widget.rendered=widgetTurn(now,widget.rendered,widgetRenderMs);
                                        widget.drawn=now;
                                        widget.stale=false;
                                        const auto reflected=widget.delivered;
                                        auto view=process.renderWidget(widget.id,widget.values,widget.room,widget.style);
                                        if(!view||slot.cancel.stop_requested()){failed=true;break;}
                                        if(!widget.view||*widget.view!=*view)
                                            widget.view=std::make_shared<const ViewNode>(std::move(*view));
                                        widget.reflected=reflected;
                                    }
                                    if(failed)break;
                                    std::vector<PluginWidgetState> drawn;
                                    for(const auto& widget:widgets)drawn.push_back({widget.id,widget.view,widget.reflected});
                                    if(drawn!=status.widgets){
                                        status.widgets=std::move(drawn);
                                        publish(status);
                                    }
                                }
                                if(searches&&!told.query){
                                    // Stopped, or the text is for others: a question under way is taken back, its
                                    // candidates go, and what is typed meanwhile is not asked about later either.
                                    std::vector<Chosen> picked;
                                    {
                                        std::lock_guard lock(mutex_);
                                        // One chosen before the text went to others still counts, and says nothing of
                                        // that text. After a stop by the user it does not.
                                        if(pluginTold(manifest,pluginStoppedPermissions(stops_,manifest.id)).query)
                                            for(const auto& each:chosen_)if(each.plugin==status.id)picked.push_back(each);
                                        std::erase_if(chosen_,[&](const Chosen& each){return each.plugin==status.id;});
                                    }
                                    for(const auto& chosen:picked)process.activateSearch(chosen.result,chosen.generation);
                                    if(searching){
                                        process.cancelSearch(searchAsked);
                                        process.abandonSearch();
                                        searching=false;
                                    }
                                    if(status.search){status.search.reset();publish(status);}
                                    bool stillWithheld=true;
                                    {
                                        std::lock_guard lock(mutex_);
                                        // Re-check under the same lock: a routed search for this plugin may have
                                        // arrived since states(), so do not swallow its generation as skipped.
                                        const bool allowed=pluginTold(manifest,pluginStoppedPermissions(stops_,manifest.id)).query;
                                        stillWithheld=!allowed||!searchRouted(status.id);
                                        if(stillWithheld)searchSeen=searchAsked=searchGeneration_;
                                    }
                                    if(!stillWithheld)continue;
                                }else if(searches){
                                    std::wstring query;
                                    uint64_t wanted=0;
                                    std::vector<Chosen> picked;
                                    {
                                        std::lock_guard lock(mutex_);
                                        wanted=searchGeneration_;
                                        // Looked at again with the text: a stop may have come since states(), while
                                        // the plugin was drawing or running an action.
                                        const auto held=queryStopped_.find(status.id);
                                        if(wanted!=searchAsked&&(held==queryStopped_.end()||wanted>held->second)&&
                                            searchRouted(status.id)&&
                                            pluginTold(manifest,pluginStoppedPermissions(stops_,manifest.id)).query)
                                            query=searchQuery_;
                                        for(auto at=chosen_.begin();at!=chosen_.end();){
                                            if(at->plugin!=status.id){++at;continue;}
                                            picked.push_back(std::move(*at));
                                            at=chosen_.erase(at);
                                        }
                                    }
                                    // Before the query is let go: choosing closes the launcher.
                                    for(const auto& chosen:picked)process.activateSearch(chosen.result,chosen.generation);
                                    if(searching){
                                        if(auto answer=process.takeSearch()){
                                            searching=false;
                                            if(searchAsked==wanted){
                                                status.search=PluginSearchState{searchAsked,std::move(*answer)};
                                                publish(status);
                                            }
                                        }else if(GetTickCount64()>=process.searchDeadline()){
                                            // Too late to be of use; the plugin goes on running.
                                            process.abandonSearch();
                                            searching=false;
                                        }
                                    }
                                    if(wanted!=searchSeen){
                                        if(searching&&searchAsked==searchSeen)process.cancelSearch(searchAsked);
                                        searchSeen=wanted;
                                        if(status.search){status.search.reset();publish(status);}
                                    }
                                    // One question at a time; a newer query waits and only the latest is asked.
                                    if(!searching&&searchAsked!=wanted&&!query.empty()){
                                        searchAsked=wanted;
                                        searching=process.sendSearch(query,wanted);
                                    }
                                }
                                if(arrived&&now>=drained+drainMs){
                                    arrived=false;
                                    drained=now;
                                    if(process.takeInvalidated()){
                                        stale=panelStale=true;
                                        redrawWidgets();
                                    }
                                    forward();
                                    continue;
                                }
                                if(!process.error().empty())break;
                                const auto timeoutAt=[&](ULONGLONG due){
                                    const auto tick=GetTickCount64();
                                    return tick<due?static_cast<DWORD>(due-tick):0;
                                };
                                DWORD timeout=stale&&topbar?timeoutAt(rendered+renderMs):INFINITE;
                                for(const auto& widget:widgets)if(widget.stale)
                                    timeout=std::min(timeout,timeoutAt(redrawAt(widget,GetTickCount64())));
                                if(arrived)timeout=std::min(timeout,timeoutAt(drained+drainMs));
                                if(panelStale&&!openedPanel.empty())
                                    timeout=std::min(timeout,timeoutAt(panelRendered+panelRenderMs));
                                if(sliderWaiting)timeout=std::min(timeout,timeoutAt(sliderSent+sliderMs));
                                if(searching)timeout=std::min(timeout,timeoutAt(process.searchDeadline()));
                                if(eventDue)timeout=std::min(timeout,timeoutAt(eventDue));
                                if(monitored&&sampled)timeout=std::min(timeout,timeoutAt(sampled+sampleMs));
                                HANDLE events[]{slot.command,process.processHandle(),slot.arrival};
                                // An awaited search answer is taken as soon as it arrives.
                                const auto result=WaitForMultipleObjects(arrived&&!searching?2:3,events,FALSE,timeout);
                                if(result==WAIT_OBJECT_0+2)arrived=true;
                                if(result==WAIT_OBJECT_0+1||result==WAIT_FAILED)break;
                            }
                        }
                        forward();
                        {
                            std::lock_guard lock(mutex_);
                            auto& record=records_[status.id];
                            record.messagesBefore+=process.traffic().sent+process.traffic().received;
                            record.usage.messages=record.messagesBefore;
                            record.startedAt=0;
                            if(!slot.cancel.stop_requested()){
                                if(process.errorCode()==PluginError::timeout)++record.usage.timeouts;
                                else ++record.usage.errors;
                            }
                        }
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
                            status.widgets.clear();
                            status.search.reset();
                            process.stop();
                            publishStopped(status,ran);
                        }
                    }
                };
                slot.worker=std::thread([this,&slot,status,execute=std::move(execute)]() mutable {
                    try{execute(status);}
                    catch(...){
                        status.state=PluginState::failed;
                        status.error=L"the plugin worker ended unexpectedly";
                        status.code=PluginError::launch;
                        status.phase=L"worker";
                        publish(status);
                    }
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
        workers_=owners.size();
        ++rounds_;
    }
    // Signal all owners first. Each owner uses this same shutdown deadline before closing its job.
    const auto deadline=GetTickCount64()+limits_.stopMs;
    for(auto& owner:owners)owner->stop(deadline);
    owners.clear();
}
}
