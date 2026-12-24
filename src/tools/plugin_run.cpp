#include "tools/plugin_run.h"
#include "tools/plugin_drawing.h"
#include <map>

namespace dx::tools {
using winrt::Windows::Data::Json::JsonObject;
namespace {
struct Arrival {
    HANDLE value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    Arrival()=default;
    ~Arrival(){if(value)CloseHandle(value);}
    Arrival(const Arrival&)=delete;
    Arrival& operator=(const Arrival&)=delete;
};
size_t parts(const ViewNode& node) {
    size_t count=1;
    for(const auto& child:node.children)count+=parts(child);
    return count;
}

// One plugin from its start to its end.
class Run {
public:
    Run(const PluginManifest& manifest,Report& report,bool show) : manifest_(manifest),report_(report),show_(show),plugin(manifest,limits) {}

    // Starts it and tells it what the application tells before it asks for a drawing.
    bool begin() {
        if(!arrival_.value){
            report_.step(L"initialize",L"launch",L"Could not create an arrival event.");
            return false;
        }
        plugin.signalOnArrival(arrival_.value);
        if(!plugin.start())return failed(L"initialize");
        report_.step(L"initialize",L"ok",plugin.sdkVersion().empty()?std::wstring{}:L"SDK "+plugin.sdkVersion());
        if(manifest_.settings){
            if(!plugin.sendEvent(L"settings.changed",pluginValuesEvent(manifest_,loadPluginValues({},manifest_))))return failed(L"settings");
            report_.step(L"settings",L"ok",L"Default settings queued.");
        }
        for(const auto& kind:pluginEventKinds()){
            if(!manifest_.has(kind.permission))continue;
            const auto phase=kind.permission.substr(kind.permission.find(L':')+1);
            const auto sample=samplePluginEvent(kind.event);
            if(!sample||!plugin.sendEvent(kind.event,sample))return failed(phase);
            report_.step(phase,L"ok",L"Example of "+std::wstring(kind.event)+L" queued.");
        }
        return true;
    }
    // Asks it to end, and looks at how it did.
    int finish() {
        logs();
        plugin.requestStop();
        if(!plugin.waitForExit(limits.stopMs)){
            report_.step(L"shutdown",L"timeout",L"The job was terminated after the grace period.");
            return 4;
        }
        DWORD code{};
        if(!GetExitCodeProcess(plugin.processHandle(),&code)||code){
            report_.step(L"shutdown",L"exited",L"The child did not exit successfully.");
            return 4;
        }
        plugin.stop();
        report_.step(L"shutdown",L"ok",L"Process exited and job was closed.");
        return 0;
    }
    // Why the plugin or the talk with it ended, with what the plugin itself logged about it.
    bool failed(std::wstring_view phase) {
        const auto code=plugin.errorCode();
        const auto name=winrt::to_hstring(pluginErrorName(code));
        auto message=plugin.error();
        for(const auto& line:plugin.takeLog())message+=(message.empty()?L"":L"\n")+(L"log: "+line);
        report_.step(phase,code==PluginError::none?std::wstring_view(L"exited"):std::wstring_view(name),message);
        return false;
    }
    // Until done() says so. False when the time is over or the plugin has ended.
    template<class Done> bool until(Done done,DWORD ms) {
        const auto due=GetTickCount64()+ms;
        while(!done()){
            if(!plugin.connected()||!plugin.error().empty())return false;
            const auto now=GetTickCount64();
            if(now>=due)return false;
            if(WaitForSingleObject(arrival_.value,static_cast<DWORD>(due-now))==WAIT_FAILED)return false;
        }
        return true;
    }
    bool ended() const { return !plugin.connected()||!plugin.error().empty(); }
    void logs() {
        for(const auto& line:plugin.takeLog())if(show_)report_.step(L"log",L"ok",line);
    }
    std::wstring shown(std::wstring drawing) const { return show_?std::move(drawing):std::wstring{}; }

private:
    const PluginManifest& manifest_;
    Report& report_;
    bool show_{};
    Arrival arrival_; // Outlives the process that signals it.
public:
    PluginLimits limits;
    PluginProcess plugin;
};
}

JsonObject samplePluginEvent(std::wstring_view event) {
    if(event==L"theme.changed")return pluginThemeEvent({true,false,RGB(0,100,180)});
    if(event==L"media.changed")return pluginMediaEvent({true,L"Sample title",L"Sample artist"});
    if(event==L"window.foreground")return pluginForegroundEvent(L"notepad.exe");
    if(event==L"power.changed")return pluginPowerEvent({L"battery",80,0});
    if(event==L"display.changed")return pluginDisplayEvent({1,1920,1080,100});
    if(event==L"network.changed")return pluginNetworkEvent({L"internet",false});
    if(event==L"apps.changed")return pluginAppsEvent({L"notepad.exe",L"explorer.exe"});
    return nullptr;
}

int smokePlugin(const PluginManifest& manifest,const SmokeOptions& options,Report& report) {
    Run run(manifest,report,options.show);
    auto& plugin=run.plugin;
    const auto failure=[&](std::wstring_view phase){run.failed(phase);return 4;};
    if(!run.begin())return 4;
    std::optional<std::vector<PluginItem>> items{std::in_place};
    if(manifest.offers(L"topbar")){
        items=plugin.render(L"topbar");
        if(!items)return failure(L"render");
        report.step(L"render",L"ok",L"Top bar items: "+std::to_wstring(items->size()),run.shown(describeDrawing(*items)));
    }
    if(manifest.offers(L"panel")){
        const auto opener=std::find_if(items->begin(),items->end(),[](const PluginItem& item){return !item.panel.empty();});
        if(opener==items->end())report.step(L"panel",L"ok",L"No top bar button opens a panel now.");
        else{
            if(!plugin.sendPanelState(opener->panel,true))return failure(L"panel");
            const auto view=plugin.renderPanel(opener->panel);
            if(!view)return failure(L"panel");
            report.step(L"panel",L"ok",L"Panel \""+opener->panel+L"\" drawn with "+std::to_wstring(parts(*view))+L" parts.",
                run.shown(describeDrawing(*view)));
            plugin.sendPanelState(opener->panel,false);
        }
    }
    for(const auto& widget:manifest.widgets){
        if(!plugin.sendWidgetState(widget.id,true))return failure(L"widget");
        const auto view=plugin.renderWidget(widget.id);
        if(!view)return failure(L"widget");
        report.step(L"widget",L"ok",L"Widget \""+widget.id+L"\" drawn with "+std::to_wstring(parts(*view))+L" parts.",
            run.shown(describeDrawing(*view)));
        plugin.sendWidgetState(widget.id,false);
    }
    if(!options.quickAction.empty()){
        const auto outcome=plugin.runQuickAction(options.quickAction);
        if(!outcome){
            if(!plugin.error().empty())return failure(L"quickAction");
            report.step(L"quickAction",L"failed",L"The manifest declares no quick action with this id.");
            return 2;
        }
        report.step(L"quickAction",outcome->done?L"ok":L"failed",outcome->message);
        if(!outcome->done)return 4;
    }else if(!manifest.quickActions.empty())
        report.step(L"quickAction",L"ok",std::to_wstring(manifest.quickActions.size())+L" declared; --quick-action ID runs one.");
    if(manifest.offers(L"search")){
        // A plugin may have nothing for this text; that it answers in time is what is checked.
        if(!plugin.sendSearch(options.query.empty()?std::wstring(L"1+1"):options.query,1))return failure(L"search");
        std::optional<std::vector<PluginSearchResult>> answer;
        if(!run.until([&]{return (answer=plugin.takeSearch()).has_value();},run.limits.requestMs)){
            if(run.ended())return failure(L"search");
            report.step(L"search",L"timeout",L"No answer within "+std::to_wstring(run.limits.requestMs)+L" ms.");
            return 4;
        }
        report.step(L"search",L"ok",L"Results: "+std::to_wstring(answer->size()),run.shown(describeDrawing(*answer)));
    }
    if(!options.action.empty()){
        const bool drawn=std::any_of(items->begin(),items->end(),[&](const PluginItem& item){
            return item.type==PluginItemType::button&&item.id==options.action;
        });
        if(!drawn){
            report.step(L"action",L"button_missing");
            return 4;
        }
        plugin.takeInvalidated();
        if(!plugin.sendAction(options.action))return failure(L"action");
        report.step(L"action",L"ok",L"Action notification queued.");
        if(options.expectChange){
            if(!run.until([&]{return plugin.takeInvalidated();},run.limits.requestMs)){
                if(run.ended())return failure(L"invalidate");
                report.step(L"invalidate",L"timeout");
                return 4;
            }
            report.step(L"invalidate",L"ok");
            const auto next=plugin.render(L"topbar"); // --action names a top bar button.
            if(!next)return failure(L"render_after_action");
            if(*next==*items){
                report.step(L"render_after_action",L"unchanged");
                return 4;
            }
            report.step(L"render_after_action",L"ok",{},run.shown(describeDrawing(*next)));
        }
    }
    return run.finish();
}

int runPluginScript(const PluginManifest& manifest,const std::vector<ScriptStep>& steps,bool show,Report& report) {
    using Kind=ScriptStep::Kind;
    Run run(manifest,report,show);
    auto& plugin=run.plugin;
    if(!run.begin())return 4;
    std::map<std::wstring,std::wstring> drawings;            // The last of each surface, as text.
    std::map<std::wstring,ViewNode> views;                   // Of the open panels and the widgets on screen.
    std::map<std::wstring,std::vector<PluginValue>> settings; // Of the widgets, as the script gave them last.
    std::optional<std::vector<PluginItem>> bar;
    uint64_t searches=0;
    const auto panelName=[](const std::wstring& id){return L"panel "+id;};
    const auto widgetName=[](const std::wstring& id){return L"widget "+id;};
    // Draws a panel or widget, which comes on screen with its first drawing.
    const auto draw=[&](bool widget,const std::wstring& id)->const ViewNode* {
        const auto name=widget?widgetName(id):panelName(id);
        if(!views.contains(name)&&!(widget?plugin.sendWidgetState(id,true):plugin.sendPanelState(id,true)))return nullptr;
        auto view=widget?plugin.renderWidget(id,settings[id]):plugin.renderPanel(id);
        if(!view)return nullptr;
        return &(views[name]=std::move(*view));
    };
    size_t number=0;
    for(const auto& step:steps){
        const auto label=L"step "+std::to_wstring(++number);
        const auto title=step.name+(step.id.empty()?std::wstring{}:L" "+step.id);
        const auto refuse=[&](std::wstring_view code,const std::wstring& why,const std::wstring& drawn={}){
            report.step(label,code,title+L": "+why,drawn);
            for(const auto& line:plugin.takeLog())report.step(L"log",L"ok",line);
            return 4;
        };
        const auto broken=[&]{run.failed(label+L" "+title);return 4;};
        // What was drawn against what the step wants. The text is reported where it does not fit, with or without --show.
        const auto compare=[&](const std::wstring& surface,const std::wstring& drawing)->int {
            const auto before=drawings.find(surface);
            const bool same=before!=drawings.end()&&before->second==drawing,first=before==drawings.end();
            drawings[surface]=drawing;
            for(const auto& wanted:step.contains)
                if(drawing.find(wanted)==std::wstring::npos)return refuse(L"mismatch",L"\""+wanted+L"\" is not there.",drawing);
            for(const auto& unwanted:step.lacks)
                if(drawing.find(unwanted)!=std::wstring::npos)return refuse(L"mismatch",L"\""+unwanted+L"\" is there.",drawing);
            if(step.changes&&first)return refuse(L"mismatch",L"\"changes\" needs an earlier drawing.",drawing);
            if(step.changes&&same)return refuse(L"unchanged",L"it looks as it did before.",drawing);
            report.step(label,L"ok",title,run.shown(drawing));
            return 0;
        };
        // Sent: the plugin may have to ask to be drawn again. Requests from before a drawing, an input or an event
        // do not count: what was drawn or sent since then is newer.
        const auto sent=[&]{
            if(step.redraw&&!run.until([&]{return plugin.takeInvalidated();},step.within)){
                if(run.ended())return broken();
                return refuse(L"no_redraw",L"invalidate() was not called within "+std::to_wstring(step.within)+L" ms.");
            }
            report.step(label,L"ok",title);
            return 0;
        };
        int code=0;
        switch(step.kind){
        case Kind::topbar:
            plugin.takeInvalidated();
            bar=plugin.render(L"topbar");
            if(!bar)return broken();
            code=compare(L"topbar",describeDrawing(*bar));
            break;
        case Kind::press:{
            if(!bar&&!(bar=plugin.render(L"topbar")))return broken();
            const auto button=std::find_if(bar->begin(),bar->end(),[&](const PluginItem& item){
                return item.type==PluginItemType::button&&item.id==step.id;});
            if(button==bar->end())return refuse(L"button_missing",L"the top bar has no such button.",describeDrawing(*bar));
            if(!button->panel.empty())return refuse(L"opens_panel",L"this button opens the panel \""+button->panel+L"\"; use the step \"panel\".");
            plugin.takeInvalidated();
            if(!plugin.sendAction(step.id))return broken();
            code=sent();
            break;
        }
        case Kind::panel:case Kind::widget:{
            const bool widget=step.kind==Kind::widget;
            if(widget&&step.data)settings[step.id]=pluginValuesFrom(*manifest.widget(step.id)->settings,step.data);
            plugin.takeInvalidated();
            const auto* view=draw(widget,step.id);
            if(!view)return broken();
            code=compare(widget?widgetName(step.id):panelName(step.id),describeDrawing(*view));
            break;
        }
        case Kind::closePanel:case Kind::hideWidget:{
            const bool widget=step.kind==Kind::hideWidget;
            if(!views.erase(widget?widgetName(step.id):panelName(step.id)))return refuse(L"not_shown",L"it is not on screen.");
            if(!(widget?plugin.sendWidgetState(step.id,false):plugin.sendPanelState(step.id,false)))return broken();
            code=sent();
            break;
        }
        case Kind::use:{
            const auto name=step.onWidget?widgetName(step.surface):panelName(step.surface);
            const auto known=views.find(name);
            const auto* view=known==views.end()?draw(step.onWidget,step.surface):&known->second;
            if(!view)return broken();
            const auto* part=viewPart(*view,step.id);
            if(!part)return refuse(L"part_missing",name+L" has no such part that takes input.",describeDrawing(*view));
            if(part->disabled)return refuse(L"part_disabled",L"the user could not use it now.",describeDrawing(*view));
            PluginPanelInput input;
            input.id=step.id;
            switch(part->type){
            case ViewType::toggle:
                if(step.number||!step.item.empty())return refuse(L"value",L"a toggle takes true or false.");
                input.on=step.on.value_or(!part->on);
                break;
            case ViewType::slider:
                if(!step.number||*step.number<part->minimum||*step.number>part->maximum)
                    return refuse(L"value",L"the slider takes a number within its range.",describeDrawing(*view));
                input.number=step.number;
                break;
            case ViewType::list:
                if(std::none_of(part->entries.begin(),part->entries.end(),[&](const ViewEntry& entry){return entry.id==step.item;}))
                    return refuse(L"value",L"\"item\" has to name a row of the list.",describeDrawing(*view));
                input.item=step.item;
                break;
            default:
                if(step.number||step.on||!step.item.empty())return refuse(L"value",L"a button takes no value.");
            }
            plugin.takeInvalidated();
            if(!(step.onWidget?plugin.sendWidgetInput(step.surface,input):plugin.sendPanelInput(step.surface,input)))return broken();
            code=sent();
            break;
        }
        case Kind::settings:
            plugin.takeInvalidated();
            if(!plugin.sendEvent(L"settings.changed",pluginSettingsData(*manifest.settings,pluginValuesFrom(*manifest.settings,step.data))))
                return broken();
            code=sent();
            break;
        case Kind::event:{
            plugin.takeInvalidated();
            const auto data=step.data?step.data:samplePluginEvent(step.id);
            if(!data||!plugin.sendEvent(step.id,data))return broken();
            code=sent();
            break;
        }
        case Kind::search:{
            if(!plugin.sendSearch(step.query,++searches))return broken();
            std::optional<std::vector<PluginSearchResult>> answer;
            if(!run.until([&]{return (answer=plugin.takeSearch()).has_value();},run.limits.requestMs)){
                if(run.ended())return broken();
                return refuse(L"timeout",L"no answer within "+std::to_wstring(run.limits.requestMs)+L" ms.");
            }
            code=compare(L"search",describeDrawing(*answer));
            break;
        }
        case Kind::activate:
            if(!searches)return refuse(L"value",L"a result is chosen after a step \"search\".");
            plugin.takeInvalidated();
            if(!plugin.activateSearch(step.id,searches))return broken();
            code=sent();
            break;
        case Kind::quickAction:{
            plugin.takeInvalidated();
            const auto outcome=plugin.runQuickAction(step.id);
            if(!outcome)return broken();
            if(outcome->done!=step.succeeds)
                return refuse(L"mismatch",outcome->done?L"it was done, and should not have been.":L"it was not done: "+outcome->message);
            for(const auto& wanted:step.contains)
                if(outcome->message.find(wanted)==std::wstring::npos)
                    return refuse(L"mismatch",L"\""+wanted+L"\" is not in the message: "+outcome->message);
            code=sent();
            break;
        }
        case Kind::wait:
            // It goes on reading: a plugin that ends or breaks a rule meanwhile has failed.
            if(step.ms)run.until([&]{run.logs();return false;},step.ms);
            if(run.ended())return broken();
            code=sent();
            break;
        }
        if(code)return code;
        run.logs();
    }
    return run.finish();
}
}
