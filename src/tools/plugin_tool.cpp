#include "plugins/plugin_host.h"
#include "plugins/plugin_package.h"

#include <iostream>
#include <optional>

namespace {
using namespace dx;
using namespace winrt::Windows::Data::Json;

struct Options {
    fs::path folder,out,package;
    std::wstring action,query,quickAction;
    bool smoke{},json{},expectChange{},pack{},inspect{};
};
std::optional<Options> parse(int argc,wchar_t** argv) {
    if(argc<2)return std::nullopt;
    const std::wstring_view mode=argv[1];
    if(mode!=L"validate"&&mode!=L"smoke"&&mode!=L"pack"&&mode!=L"inspect")return std::nullopt;
    Options options;
    options.smoke=mode==L"smoke";
    options.pack=mode==L"pack";
    options.inspect=mode==L"inspect";
    for(int index=2;index<argc;++index){
        const std::wstring_view key=argv[index];
        if(key==L"--plugin-dir"&&!options.inspect&&options.folder.empty()&&index+1<argc)options.folder=argv[++index];
        else if(key==L"--out"&&options.pack&&options.out.empty()&&index+1<argc)options.out=argv[++index];
        else if(key==L"--package"&&options.inspect&&options.package.empty()&&index+1<argc)options.package=argv[++index];
        else if(key==L"--json"&&!options.json)options.json=true;
        else if(options.smoke&&key==L"--action"&&options.action.empty()&&index+1<argc){
            options.action=argv[++index];
            if(!luardex::wire::buttonId(options.action))return std::nullopt;
        }else if(options.smoke&&key==L"--quick-action"&&options.quickAction.empty()&&index+1<argc){
            options.quickAction=argv[++index];
            if(!luardex::wire::buttonId(options.quickAction))return std::nullopt;
        }else if(options.smoke&&key==L"--search"&&options.query.empty()&&index+1<argc){
            options.query=argv[++index];
            if(options.query.empty()||options.query.size()>luardex::wire::searchQueryUnits)return std::nullopt;
        }else if(options.smoke&&key==L"--expect-change"&&!options.expectChange)options.expectChange=true;
        else return std::nullopt;
    }
    if(options.inspect)return options.package.empty()?std::nullopt:std::optional{options};
    if(options.folder.empty()||(options.pack&&options.out.empty())||
        (options.expectChange&&options.action.empty()))return std::nullopt;
    return options;
}

class Report {
public:
    void step(std::wstring_view phase,std::wstring_view code,std::wstring_view message={}) {
        JsonObject record;
        record.SetNamedValue(L"phase",JsonValue::CreateStringValue(winrt::hstring(phase)));
        record.SetNamedValue(L"code",JsonValue::CreateStringValue(winrt::hstring(code)));
        record.SetNamedValue(L"ok",JsonValue::CreateBooleanValue(code==L"ok"));
        record.SetNamedValue(L"message",JsonValue::CreateStringValue(winrt::hstring(message)));
        steps_.Append(record);
    }
    int print(int exitCode,bool json) {
        if(json){
            JsonObject result;
            result.SetNamedValue(L"ok",JsonValue::CreateBooleanValue(exitCode==0));
            result.SetNamedValue(L"exitCode",JsonValue::CreateNumberValue(exitCode));
            const auto last=steps_.GetObjectAt(steps_.Size()-1);
            result.SetNamedValue(L"phase",last.GetNamedValue(L"phase"));
            result.SetNamedValue(L"code",last.GetNamedValue(L"code"));
            result.SetNamedValue(L"steps",steps_);
            std::cout<<winrt::to_string(result.Stringify())<<'\n';
        }else{
            for(const auto& step:steps_){
                const auto record=step.GetObject();
                std::cout<<winrt::to_string(record.GetNamedString(L"phase"))<<" "
                    <<winrt::to_string(record.GetNamedString(L"code"))<<" "
                    <<winrt::to_string(record.GetNamedString(L"message"))<<'\n';
            }
        }
        return exitCode;
    }
private:
    JsonArray steps_;
};

size_t parts(const ViewNode& node) {
    size_t count=1;
    for(const auto& child:node.children)count+=parts(child);
    return count;
}

struct Event {
    HANDLE value=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    ~Event(){if(value)CloseHandle(value);}
};

int pack(const Options& options,Report& report) {
    std::wstring error;
    if(!packPlugin(options.folder,options.out,error)){
        report.step(L"pack",L"package",error);
        return 3;
    }
    report.step(L"pack",L"ok",options.out.filename().wstring());
    return 0;
}
// Unpacks into a temporary folder, reports what is inside and removes it. Nothing is run or installed.
int inspect(const Options& options,Report& report) {
    std::error_code status;
    const auto staging=fs::temp_directory_path(status)/(L"LuardexPluginTool-"+std::to_wstring(GetCurrentProcessId()));
    std::wstring error=L"No temporary folder is available.";
    const auto package=status?std::nullopt:openPluginPackage(options.package,{},staging,error);
    if(!package){
        fs::remove(staging,status);
        report.step(L"inspect",L"package",error);
        return 3;
    }
    const auto& manifest=package->manifest;
    report.step(L"inspect",L"ok",manifest.id+L" "+manifest.version+L" ("+manifest.name+L")");
    report.step(L"sha256",L"ok",package->sha256);
    report.step(L"declaration",L"ok",describePluginDeclaration(manifest));
    discardPluginPackage(*package);
    fs::remove(staging,status);
    return 0;
}
int run(const Options& options,Report& report) {
    if(options.pack)return pack(options,report);
    if(options.inspect)return inspect(options,report);
    const auto loaded=loadPluginManifest(options.folder);
    if(!loaded.manifest){
        report.step(L"validate",L"manifest",loaded.error);
        return 3;
    }
    const auto host=luardexPluginHost();
    if(const auto unmet=pluginUnmetRequirement(*loaded.manifest,host);!unmet.empty()){
        report.step(L"validate",L"unsupported",unmet);
        return 3;
    }
    if(!pluginRunnable(*loaded.manifest,host)){
        report.step(L"validate",L"unsupported",L"The application has nowhere to show this plugin: a topbar contribution, widgets or search are needed.");
        return 3;
    }
    report.step(L"validate",L"ok",L"Manifest, entry path, API and contribution checked.");
    if(!options.smoke)return 0;
    const auto failure=[&](std::wstring_view phase,const PluginProcess& plugin){
        const auto code=plugin.errorCode();
        report.step(phase,code==PluginError::none?winrt::hstring{L"exited"}:winrt::to_hstring(pluginErrorName(code)),
            plugin.error());
        return 4;
    };
    Event arrival;
    if(!arrival.value){
        report.step(L"initialize",L"launch",L"Could not create an arrival event.");
        return 4;
    }
    PluginLimits limits;
    PluginProcess plugin(*loaded.manifest,limits);
    plugin.signalOnArrival(arrival.value);
    if(!plugin.start())return failure(L"initialize",plugin);
    report.step(L"initialize",L"ok",plugin.sdkVersion().empty()?std::wstring{}:L"SDK "+plugin.sdkVersion());
    if(loaded.manifest->settings){
        if(!plugin.sendEvent(L"settings.changed",pluginValuesEvent(*loaded.manifest,loadPluginValues({},*loaded.manifest))))
            return failure(L"settings",plugin);
        report.step(L"settings",L"ok",L"Default settings queued.");
    }
    if(loaded.manifest->has(L"events:theme")){
        if(!plugin.sendEvent(L"theme.changed",pluginThemeEvent({true,false,RGB(0,100,180)})))
            return failure(L"theme",plugin);
        report.step(L"theme",L"ok",L"Synthetic theme queued.");
    }
    if(loaded.manifest->has(L"events:media")){
        if(!plugin.sendEvent(L"media.changed",pluginMediaEvent({true,L"Sample title",L"Sample artist"})))
            return failure(L"media",plugin);
        report.step(L"media",L"ok",L"Synthetic media queued.");
    }
    if(loaded.manifest->has(L"events:window")){
        if(!plugin.sendEvent(L"window.foreground",pluginForegroundEvent(L"notepad.exe")))
            return failure(L"window",plugin);
        report.step(L"window",L"ok",L"Synthetic foreground program queued.");
    }
    if(loaded.manifest->has(L"events:power")){
        if(!plugin.sendEvent(L"power.changed",pluginPowerEvent({L"battery",80,0})))
            return failure(L"power",plugin);
        report.step(L"power",L"ok",L"Synthetic power state queued.");
    }
    if(loaded.manifest->has(L"events:display")){
        if(!plugin.sendEvent(L"display.changed",pluginDisplayEvent({1,1920,1080,100})))
            return failure(L"display",plugin);
        report.step(L"display",L"ok",L"Synthetic screen layout queued.");
    }
    if(loaded.manifest->has(L"events:network")){
        if(!plugin.sendEvent(L"network.changed",pluginNetworkEvent({L"internet",false})))
            return failure(L"network",plugin);
        report.step(L"network",L"ok",L"Synthetic network state queued.");
    }
    if(loaded.manifest->has(L"events:apps")){
        if(!plugin.sendEvent(L"apps.changed",pluginAppsEvent({L"notepad.exe",L"explorer.exe"})))
            return failure(L"apps",plugin);
        report.step(L"apps",L"ok",L"Synthetic program list queued.");
    }
    const bool topbar=loaded.manifest->offers(L"topbar");
    std::optional<std::vector<PluginItem>> items{std::in_place};
    if(topbar){
        items=plugin.render(L"topbar");
        if(!items)return failure(L"render",plugin);
        report.step(L"render",L"ok",L"Top bar items: "+std::to_wstring(items->size()));
    }
    if(loaded.manifest->offers(L"panel")){
        const auto opener=std::find_if(items->begin(),items->end(),[](const PluginItem& item){return !item.panel.empty();});
        if(opener==items->end())report.step(L"panel",L"ok",L"No top bar button opens a panel now.");
        else{
            if(!plugin.sendPanelState(opener->panel,true))return failure(L"panel",plugin);
            const auto view=plugin.renderPanel(opener->panel);
            if(!view)return failure(L"panel",plugin);
            report.step(L"panel",L"ok",L"Panel \""+opener->panel+L"\" drawn with "+
                std::to_wstring(parts(*view))+L" parts.");
            plugin.sendPanelState(opener->panel,false);
        }
    }
    for(const auto& widget:loaded.manifest->widgets){
        if(!plugin.sendWidgetState(widget.id,true))return failure(L"widget",plugin);
        const auto view=plugin.renderWidget(widget.id);
        if(!view)return failure(L"widget",plugin);
        report.step(L"widget",L"ok",L"Widget \""+widget.id+L"\" drawn with "+std::to_wstring(parts(*view))+L" parts.");
        plugin.sendWidgetState(widget.id,false);
    }
    if(!options.quickAction.empty()){
        const auto outcome=plugin.runQuickAction(options.quickAction);
        if(!outcome){
            if(!plugin.error().empty())return failure(L"quickAction",plugin);
            report.step(L"quickAction",L"failed",L"The manifest declares no quick action with this id.");
            return 2;
        }
        report.step(L"quickAction",outcome->done?L"ok":L"failed",outcome->message);
        if(!outcome->done)return 4;
    }else if(!loaded.manifest->quickActions.empty())
        report.step(L"quickAction",L"ok",std::to_wstring(loaded.manifest->quickActions.size())+
            L" declared; --quick-action ID runs one.");
    if(loaded.manifest->offers(L"search")){
        // A plugin may have nothing for this text; that it answers in time is what is checked.
        if(!plugin.sendSearch(options.query.empty()?std::wstring(L"1+1"):options.query,1))
            return failure(L"search",plugin);
        const auto due=GetTickCount64()+limits.requestMs;
        std::optional<std::vector<PluginSearchResult>> answer;
        while(!(answer=plugin.takeSearch())&&plugin.connected()&&plugin.error().empty()){
            const auto now=GetTickCount64();
            if(now>=due||WaitForSingleObject(arrival.value,static_cast<DWORD>(due-now))!=WAIT_OBJECT_0)break;
        }
        if(!answer){
            if(!plugin.error().empty()||!plugin.connected())return failure(L"search",plugin);
            report.step(L"search",L"timeout",L"No answer within "+std::to_wstring(limits.requestMs)+L" ms.");
            return 4;
        }
        report.step(L"search",L"ok",L"Results: "+std::to_wstring(answer->size()));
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
        if(!plugin.sendAction(options.action))return failure(L"action",plugin);
        report.step(L"action",L"ok",L"Action notification queued.");
        if(options.expectChange){
            const auto due=GetTickCount64()+limits.requestMs;
            bool invalidated=false;
            while(!(invalidated=plugin.takeInvalidated())&&plugin.connected()&&plugin.error().empty()){
                const auto now=GetTickCount64();
                if(now>=due||WaitForSingleObject(arrival.value,static_cast<DWORD>(due-now))!=WAIT_OBJECT_0)break;
            }
            if(!invalidated){
                if(!plugin.error().empty()||!plugin.connected())return failure(L"invalidate",plugin);
                report.step(L"invalidate",L"timeout");
                return 4;
            }
            report.step(L"invalidate",L"ok");
            const auto next=plugin.render(L"topbar"); // --action names a top bar button.
            if(!next)return failure(L"render_after_action",plugin);
            if(*next==*items){
                report.step(L"render_after_action",L"unchanged");
                return 4;
            }
            report.step(L"render_after_action",L"ok");
        }
    }
    plugin.requestStop();
    if(!plugin.waitForExit(limits.stopMs)){
        report.step(L"shutdown",L"timeout",L"The job was terminated after the grace period.");
        return 4;
    }
    DWORD code{};
    if(!GetExitCodeProcess(plugin.processHandle(),&code)||code){
        report.step(L"shutdown",L"exited",L"The child did not exit successfully.");
        return 4;
    }
    plugin.stop();
    report.step(L"shutdown",L"ok",L"Process exited and job was closed.");
    return 0;
}
}

int wmain(int argc,wchar_t** argv) {
    winrt::init_apartment();
    const auto options=parse(argc,argv);
    Report report;
    if(!options){
        const bool json=std::any_of(argv+1,argv+argc,[](const wchar_t* arg){return std::wstring_view(arg)==L"--json";});
        report.step(L"arguments",L"usage",
            L"LuardexPluginTool (validate|smoke) --plugin-dir FOLDER [--json] [--action ID [--expect-change]] [--quick-action ID] | "
            L"pack --plugin-dir FOLDER --out FILE [--json] | inspect --package FILE [--json]");
        return report.print(2,json);
    }
    const auto result=run(*options,report);
    return report.print(result,options->json);
}
