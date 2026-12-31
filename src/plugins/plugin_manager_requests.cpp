#include "plugins/plugin_manager.h"
#include "plugins/plugin_typing.h"
#include <algorithm>
#include <cwctype>
// What the application asks of the plugins and is told about them. Everything here is short and holds mutex_; the
// work is done by PluginManager::run() (plugin_manager.cpp), which these wake. press() is there as well, beside the
// search for a button that it shares with the workers.

namespace dx {
namespace {
constexpr size_t panelInputLimit=16; // Also the waiting inputs of one plugin's widgets.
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
}
