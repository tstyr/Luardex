#include "app/app.h"
#include "app/tool/plugin_list_cache.h"
#include "plugins/plugin_reason.h"
#include "plugins/plugin_state_text.h"
#include <shellscalingapi.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

namespace dx {
namespace {
PluginListCache<std::vector<PluginManifestResult>> pageList;
std::vector<PluginManifestResult> readPlugins(const fs::path& folder) {
    return folder.empty()?std::vector<PluginManifestResult>{}:discoverPlugins(folder);
}
}
PluginPageList shownPluginList() { return pageList.get(pluginFolder(),readPlugins); }
PluginPageList readPluginList() { return pageList.reread(pluginFolder(),readPlugins); }
void forgetPluginList() { pageList.invalidate(); }

void App::syncPlugins() {
    // Nothing is run in safe mode or a review run, and no thread exists until a plugin is turned on.
    const auto folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty())return;
    if(!plugins){
        if(cfg.plugins.empty())return;
        const HWND owner=bar;
        plugins=std::make_unique<PluginManager>(folder,[owner]{PostMessageW(owner,pluginsReady,0,0);},PluginLimits{},
            [](const std::wstring& id,const std::wstring& line){pluginLog(id+L": "+line);},dataPath());
        plugins->setTheme({lightTheme(),contrast,settledAccent()});
        plugins->setSceneSuspended(layoutProfile(activeLayout).suspendHeavyPlugins);
        sendPluginMedia();
        sendPluginPower();
        sendPluginDisplay();
        sendPluginWeather();
    }
    plugins->setStops(cfg.pluginStops); // First: a plugin that starts must not be told what was stopped.
    plugins->setEnabled(cfg.plugins);
    widgetUi.deskPlugins.reset();
    syncDeskWidgets();
}

void App::sendPluginMedia() {
    if(plugins)plugins->setMedia({snapshot.media.playing,snapshot.media.title,snapshot.media.artist});
}

void App::sendPluginPower() {
    if(!plugins)return;
    SYSTEM_POWER_STATUS status{};
    PluginPower power{L"unknown",-1,pluginResumes};
    if(GetSystemPowerStatus(&status)){
        if(status.ACLineStatus<2)power.source=status.ACLineStatus?L"ac":L"battery";
        if(status.BatteryFlag!=255&&!(status.BatteryFlag&128)&&status.BatteryLifePercent!=255)
            power.percent=status.BatteryLifePercent;
    }
    plugins->setPower(std::move(power));
}

void App::sendPluginDisplay() {
    if(!plugins)return;
    // Of the main display, which need not be the one that the bar is on.
    const auto main=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{sizeof(info)};
    UINT across{},down{};
    const bool known=GetMonitorInfoW(main,&info)!=FALSE;
    const RECT area=known?info.rcMonitor:screen.rcMonitor;
    const UINT scale=known&&SUCCEEDED(GetDpiForMonitor(main,MDT_EFFECTIVE_DPI,&across,&down))&&across?across:dpi;
    plugins->setDisplay({GetSystemMetrics(SM_CMONITORS),width(area),height(area),MulDiv(scale,100,96)});
}

void App::sendPluginWeather() {
    if(!plugins)return;
    const bool inUse=weather&&(cfg.weatherBar||cfg.shows(BuiltInWidget::weather))&&!cfg.city.empty();
    plugins->setWeather(pluginWeather(inUse,inUse?weather->values():Forecast{}));
}

void App::sendPluginApps() {
    if(!plugins||!plugins->wantsApps())return;
    plugins->setApps(tracker.programs());
}

void App::watchPluginNetwork() {
    const bool wanted=plugins&&!exiting&&plugins->wantsNetwork();
    if(!wanted){
        if(pluginNetworkWatch){CancelMibChangeNotify2(pluginNetworkWatch);pluginNetworkWatch=nullptr;}
        return;
    }
    if(!pluginNetworkWatch){
        const auto error=NotifyNetworkConnectivityHintChange([](PVOID context,NL_NETWORK_CONNECTIVITY_HINT){
            PostMessageW(static_cast<HWND>(context),pluginNetworkReady,0,0);
        },bar,FALSE,&pluginNetworkWatch);
        if(error!=NO_ERROR){ // The state is then read whenever a plugin changes.
            pluginNetworkWatch=nullptr;
            log(L"Network changes are not watched: "+std::to_wstring(error));
        }
    }
    // Plugins redraw far more often than they start: a held value is kept up to date by the report.
    if(!pluginNetworkWatch||plugins->needsNetwork())sendPluginNetwork();
}

void App::sendPluginNetwork() {
    if(!plugins||!plugins->wantsNetwork())return;
    NL_NETWORK_CONNECTIVITY_HINT hint{};
    PluginNetwork network{L"unknown",false};
    if(GetNetworkConnectivityHint(&hint)==NO_ERROR){
        switch(hint.ConnectivityLevel){
        case NetworkConnectivityLevelHintNone:network.connectivity=L"none";break;
        case NetworkConnectivityLevelHintLocalAccess:network.connectivity=L"local";break;
        case NetworkConnectivityLevelHintInternetAccess:network.connectivity=L"internet";break;
        case NetworkConnectivityLevelHintConstrainedInternetAccess:network.connectivity=L"constrained";break;
        default:break;
        }
        network.metered=hint.ConnectivityCost==NetworkConnectivityCostHintFixed||
            hint.ConnectivityCost==NetworkConnectivityCostHintVariable||hint.OverDataLimit||hint.Roaming;
    }
    plugins->setNetwork(std::move(network));
}

void App::sendPluginForeground() {
    if(!plugins||!plugins->wantsForeground())return;
    const auto window=GetForegroundWindow();
    DWORD pid{};
    if(window)GetWindowThreadProcessId(window,&pid);
    if(!pid||pid==GetCurrentProcessId())return; // Luardex's own windows are not another program.
    if(window!=pluginForegroundWindow||pid!=pluginForegroundPid){
        pluginForegroundWindow=window;
        pluginForegroundPid=pid;
        pluginForegroundApp=fs::path(processPath(window)).filename().wstring();
    }
    plugins->setForeground(pluginForegroundApp);
}

std::vector<PluginQuickAction> App::pluginQuickActions() const {
    return plugins?plugins->quickActions():std::vector<PluginQuickAction>{};
}

void App::runPluginQuickAction(const std::wstring& plugin,const std::wstring& action) {
    if(plugins)plugins->runQuickAction(plugin,action);
}

void App::pluginsChanged() {
    if(!plugins)return;
    sendPluginForeground(); // One that has just started is told what is in front.
    if(plugins->needsApps())sendPluginApps(); // Later changes come with the windows.
    watchPluginNetwork();
    auto next=plugins->status();
    for(const auto& plugin:next)
        if((plugin.state==PluginState::failed||plugin.state==PluginState::recovering)&&
            plugin.phase!=pluginStoppedPhase&&
            std::find(pluginSeen.begin(),pluginSeen.end(),plugin)==pluginSeen.end())
            log(L"Plugin "+plugin.id+L" stopped: "+plugin.error+
                (plugin.state==PluginState::recovering?
                    L"; starting it again in "+std::to_wstring(plugin.restartDelayMs/1000)+L" s":
                    plugin.restartLimited?L"; not started again on its own":L""));
    // The wait ended, by itself or by the user.
    for(const auto& before:pluginSeen)if(before.state==PluginState::recovering)
        for(const auto& plugin:next)
            if(plugin.id==before.id&&plugin.generation!=before.generation&&plugin.state!=PluginState::failed)
                log(L"Plugin "+plugin.id+L" is being started again");
    // The page shows states and reasons, not items: a plugin that redraws must not rebuild it.
    const bool states=!std::equal(next.begin(),next.end(),pluginSeen.begin(),pluginSeen.end(),
        [](const PluginStatus& a,const PluginStatus& b){return a.id==b.id&&a.state==b.state&&a.error==b.error&&a.hold==b.hold;});
    // A widget placed without its declaration stays so until the manifests are read again: once its plugin is found.
    const auto declares=[&](const auto& widget){return widget->undeclared&&pluginFoundSince(pluginSeen,next,widget->plugin);};
    const bool found=std::any_of(widgetUi.deskWidgets.begin(),widgetUi.deskWidgets.end(),declares)||
        std::any_of(widgetUi.deskBehind.begin(),widgetUi.deskBehind.end(),declares);
    pluginSeen=std::move(next);
    updatePluginItems();
    updatePluginPanel();
    if(found){ widgetUi.deskPlugins.reset(); syncDeskWidgets(); } // It updates them as well.
    else updateDeskWidgets();
    refreshPluginSearch();
    quickActionsSeen=pluginQuickActions();
    quickActionsChanged();
    // The gallery shows no state of a running plugin. The installed page is made again as after other changes that
    // come by themselves: not under words that are typed or composed in its filter.
    if(states&&pluginPage.gallery.installedShown()&&tool&&toolType==Tool::settings&&page==pluginsPage){
        // The lines of the rows at once: the page can have to wait. Not before the window is seen, which would
        // end the measuring that the page has just asked for.
        if(IsWindowVisible(tool)&&!toolClosing)updatePluginUsage();
        if(pluginPage.editId.empty()){
            pluginPage.stale=true;
            refreshPluginPage();
        }
    }
}

void App::updatePluginUsage() {
    const bool shown=tool&&toolType==Tool::settings&&page==pluginsPage&&IsWindowVisible(tool)&&!toolClosing&&
        pluginPage.gallery.installedShown();
    if(!shown||!plugins||!settingsBody.window){
        KillTimer(bar,pluginUsageTimer);
        if(plugins)plugins->setMonitoring(false);
        return;
    }
    bool resized=false; // A text now takes more or fewer lines than it was given room for.
    const auto show=[&](int control,const std::wstring& value){
        const HWND text=GetDlgItem(settingsBody.window,setting+control);
        if(!text)return;
        const auto before=windowText(text);
        if(before==value)return; // Unchanged figures are not drawn again.
        RECT area{};
        GetClientRect(text,&area);
        const auto tall=[&](const std::wstring& words){ // As layoutSettings() measures it.
            return ui::textSize(words.empty()?L" ":words,smallFont,std::max(1,static_cast<int>(area.right))).cy;
        };
        resized|=tall(before)!=tall(value);
        SetWindowTextW(text,value.c_str());
        InvalidateRect(text,nullptr,TRUE);
    };
    // The line under each switch as well: the page can be waiting to be made again, as under words being
    // composed, and it must not go on saying that a plugin runs while the figures under it say that it does not.
    const auto statuses=plugins->status();
    for(size_t row=0;row<pluginPage.rows.size()&&row<pluginPage.rowListed.size();++row){
        const auto& id=pluginPage.rows[row];
        if(std::find(cfg.plugins.begin(),cfg.plugins.end(),id)==cfg.plugins.end())continue;
        const auto now=std::find_if(statuses.begin(),statuses.end(),
            [&](const PluginStatus& plugin){return plugin.id==id;});
        const auto state=describePluginRow(true,pluginPage.rowListed[row],{},now==statuses.end()?nullptr:&*now,
            std::any_of(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),
                [&](const PluginWidgetPlacement& placed){return placed.plugin==id;}));
        show(pluginStateText+static_cast<int>(row),state.line+L"\n"+id);
    }
    for(const auto& usage:plugins->usage()){
        const auto row=std::find(pluginPage.rows.begin(),pluginPage.rows.end(),usage.id);
        if(row==pluginPage.rows.end())continue;
        const int number=static_cast<int>(row-pluginPage.rows.begin());
        show(pluginUsageText+number,describePluginUsage(usage));
        show(pluginFailureText+number,describePluginFailures(usage.errors+usage.timeouts,usage.lastFailure,
            std::any_of(pluginSeen.begin(),pluginSeen.end(),[&](const PluginStatus& plugin){
                return plugin.id==usage.id&&plugin.restartLimited;
            })));
    }
    // Placed again without building the page anew, which keeps what is being typed and how far it is scrolled.
    if(resized)layoutSettings();
}
bool App::handlePluginSettings(int id,SettingsChange& change) {
    if(id==pluginOpenFolder){
        const auto folder=pluginFolder();
        if(folder.empty())return true;
        std::error_code error;
        fs::create_directories(folder,error);
        if(error)MessageBoxW(tool,L"プラグインのフォルダーを作成できませんでした。",L"プラグイン",MB_OK|MB_ICONWARNING);
        else launchTarget(folder.wstring());
        return true;
    }
    if(id==pluginReload||id==pluginRetry){
        if(id==pluginRetry&&plugins)plugins->retry();
        forgetPluginList(); // Asked for: the folder is read again.
        widgetUi.deskPlugins.reset();
        syncDeskWidgets();
        buildTool();
        return true;
    }
    if(id==pluginWidgetArrange){ startWidgetArrange(); return true; } // Also on the page of the widgets.
    if(page!=pluginsPage)return false;
    if(handlePluginWidgetSettings(id,change))return true;
    // A listed plugin is got by what the files say then (listedVersion), so the page made next has to show the same.
    // Reloading the list asks for what is installed as well.
    if((id>=galleryGet&&id<galleryGet+static_cast<int>(pluginGalleryPageSize))||
        (id>=pluginUpdate&&id<pluginUpdate+pluginListLimit)||id==galleryReload)forgetPluginList();
    if(handlePluginGallery(id))return true;
    if(id==pluginAdd){
        addPluginPackage();
        return true;
    }
    if(id==pluginFilterApply){
        if(const auto control=GetDlgItem(settingsBody.window,setting+pluginFilterField))
            pluginPage.filter=windowText(control);
        pluginPage.filterDraft.reset();
        buildTool();
        return true;
    }
    const int removeRow=id-pluginRemove;
    if(removeRow>=0&&removeRow<static_cast<int>(pluginPage.rows.size())){
        removePlugin(std::wstring(pluginPage.rows[static_cast<size_t>(removeRow)])); // The page is rebuilt.
        return true;
    }
    // What is saved and what is approved go by the files as they are now, never by what the page shows.
    const auto find=[&](std::wstring_view target)->std::optional<PluginManifest>{
        const auto read=readPluginList();
        for(const auto& result:*read)
            if(result.manifest&&result.manifest->id==target)return result.manifest;
        return std::nullopt;
    };
    if(id==pluginCloseEditor){
        pluginPage.editId.clear();
        pluginPage.editWidget.clear();
        buildTool();
        return true;
    }
    if(const int at=id-pluginValue;at>=0&&pluginPage.editDefinition&&at<static_cast<int>(pluginPage.editDefinition->fields.size())){
        const auto& field=pluginPage.editDefinition->fields[static_cast<size_t>(at)];
        const auto shown=windowText(GetDlgItem(settingsBody.window,setting+id));
        std::vector<SettingOption> options;
        if(field.type==PluginField::Type::boolean)for(const auto* name:switchChoices)options.push_back({name});
        else if(field.type==PluginField::Type::choice)for(const auto& name:field.shownChoices)options.push_back({name});
        else return true; // A text box, which has nothing to open.
        const auto current=std::find_if(options.begin(),options.end(),[&](const auto& option){return option.label==shown;});
        const int selected=current==options.end()?-1:static_cast<int>(current-options.begin());
        openSettingChoices(id,std::move(options),selected);
        return true;
    }
    if(id==pluginSave){
        const auto manifest=find(pluginPage.editId);
        const auto* widget=manifest&&!pluginPage.editWidget.empty()?manifest->widget(pluginPage.editWidget):nullptr;
        const auto* definition=!manifest?nullptr:!pluginPage.editWidget.empty()?(widget?&widget->settings:nullptr):
            &manifest->settings;
        if(!definition||!*definition||*definition!=pluginPage.editDefinition){
            MessageBoxW(tool,L"設定の定義を読み込めませんでした。",L"Luardex",MB_OK|MB_ICONWARNING);
            return true;
        }
        std::vector<PluginValue> values;
        for(const auto& field:(*definition)->fields){
            const int controlId=setting+pluginValue+static_cast<int>(values.size());
            const auto control=GetDlgItem(settingsBody.window,controlId);
            auto typed=windowText(control);
            if(field.type==PluginField::Type::boolean)typed=typed==switchChoices[1]?L"true":L"false";
            else if(field.type==PluginField::Type::choice)typed=pluginChoiceWritten(field,typed);
            const auto value=control?readPluginValue(field,typed):std::nullopt;
            if(!value){
                MessageBoxW(tool,field.label.c_str(),L"プラグイン設定の値を確認してください",MB_OK|MB_ICONWARNING);
                if(control)SetFocus(control);
                return true;
            }
            values.push_back(*value);
        }
        if(widget){
            const auto placed=std::find_if(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),
                [&](const PluginWidgetPlacement& each){return each.plugin==pluginPage.editId&&each.widget==pluginPage.editWidget;});
            if(placed!=cfg.pluginWidgets.end())placed->settings=
                pluginSettingsData(**definition,values).GetNamedObject(L"values").Stringify();
            change.changed=true;
            widgetUi.deskPlugins.reset(); // As above: one read earlier may lack the declaration just used.
        }else{
            if(!savePluginValues(dataPath(),*manifest,values)){
                MessageBoxW(tool,L"プラグインの設定を保存できませんでした。",L"Luardex",MB_OK|MB_ICONWARNING);
                return true;
            }
            if(plugins)plugins->settingsChanged(pluginPage.editId);
        }
        pluginPage.editId.clear();
        pluginPage.editWidget.clear();
        buildTool();
        return true;
    }
    const int detailRow=id-pluginDetailOpen;
    if(detailRow>=0&&detailRow<static_cast<int>(pluginPage.rows.size())){
        const auto& target=pluginPage.rows[static_cast<size_t>(detailRow)];
        pluginPage.detailId=pluginPage.detailId==target?std::wstring{}:target;
        buildTool();
        return true;
    }
    const int permissionRow=id-pluginPermission;
    if(permissionRow>=0&&permissionRow<static_cast<int>(pluginPage.permissionRows.size())){
        const auto stop=pluginStopKey(pluginPage.detailId,pluginPage.permissionRows[static_cast<size_t>(permissionRow)]);
        if(!std::erase(cfg.pluginStops,stop)){
            if(cfg.pluginStops.size()>=pluginStopLimit){ // One more would not be read back.
                MessageBoxW(tool,L"これ以上は止められません。",L"プラグイン",MB_OK|MB_ICONWARNING);
                return true;
            }
            cfg.pluginStops.push_back(stop);
        }
        change.effects.plugins=true;
        change.changed=true;
        return true;
    }
    const int editorRow=id-pluginEdit;
    if(editorRow>=0&&editorRow<static_cast<int>(pluginPage.rows.size())){
        pluginPage.editId=pluginPage.rows[static_cast<size_t>(editorRow)];
        pluginPage.editWidget.clear();
        forgetPluginList(); // The fields are those that saving will ask for: it reads the files again.
        buildTool();
        if(const auto control=GetDlgItem(settingsBody.window,setting+pluginValue))SetFocus(control);
        return true;
    }
    const int restartRow=id-pluginRestart;
    if(restartRow>=0&&restartRow<static_cast<int>(pluginPage.rows.size())){
        if(!safe&&plugins)plugins->restart(pluginPage.rows[static_cast<size_t>(restartRow)]);
        return true;
    }
    const int stopRow=id-pluginStop;
    if(stopRow>=0&&stopRow<static_cast<int>(pluginPage.rows.size())){
        if(!safe&&plugins)plugins->stop(pluginPage.rows[static_cast<size_t>(stopRow)]);
        return true;
    }
    const int row=id-pluginToggle;
    if(row<0||row>=static_cast<int>(pluginPage.rows.size()))return false;
    if(safe)return true;
    const auto target=pluginPage.rows[static_cast<size_t>(row)]; // The page can be rebuilt while asking.
    if(!std::erase(cfg.plugins,target)){
        // Its files are on their way: what is approved now might not be what stays.
        if(target==pluginPage.packageChanging&&packageWorkBusy())return true;
        if(cfg.plugins.size()>=pluginMaxStandby){
            MessageBoxW(tool,(L"有効にできるプラグインは "+std::to_wstring(pluginMaxStandby)+L" 個までです。").c_str(),
                L"プラグイン",MB_OK|MB_ICONINFORMATION);
            return true;
        }
        const auto manifest=find(target);
        if(const auto unmet=manifest?pluginUnmetRequirement(*manifest):std::wstring{};!unmet.empty()){
            MessageBoxW(tool,unmet.c_str(),L"プラグイン",MB_OK|MB_ICONWARNING);
            return true;
        }
        if(!manifest||!pluginRunnable(*manifest)){
            MessageBoxW(tool,L"このプラグインには、この版で表示できる場所がありません。",L"Luardex",MB_OK|MB_ICONWARNING);
            return true;
        }
        // Read before asking: a program swapped while the question is open does not match and does not run.
        const std::wstring hash=PluginEntryFile(manifest->entry).sha256();
        if(hash.empty()){
            MessageBoxW(tool,L"プラグインのプログラムを読み取れませんでした。",L"Luardex",MB_OK|MB_ICONWARNING);
            return true;
        }
        std::wstring kept; // What stays stopped from before, so that turning it on does not read as giving it.
        for(const auto& permission:pluginStoppedPermissions(cfg.pluginStops,target))
            if(manifest->has(permission))kept+=(kept.empty()?L"\n受け取りを止めている情報: ":L"、")+
                describePluginPermission(permission).name;
        const auto question=target+L"\n\n有効にすると、このプログラムがあなたの権限で実行されます。\n\n"+
            describePluginDeclaration(*manifest)+kept+
            L"\n\n上の項目はアプリが渡す表示先と情報の範囲で、プログラムの動作を制限しません。ファイルの読み書きや通信もできます。\nプログラムの内容か権限・機能の宣言が変わった場合は起動せず、有効にし直すまで停止します。\n有効にしますか？";
        if(MessageBoxW(tool,question.c_str(),L"プラグイン",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK)return true;
        if(exiting)return true;
        if(!approvePlugin(dataPath(),*manifest,hash)){
            MessageBoxW(tool,L"プラグインの実行許可を保存できませんでした。",L"Luardex",MB_OK|MB_ICONWARNING);
            return true;
        }
        cfg.plugins.push_back(target);
    }
    change.effects.plugins=true;
    change.changed=true;
    return true;
}
// The buttons of one widget on the plugin page. A widget is kept in the settings until it is taken off.
bool App::handlePluginWidgetSettings(int id,SettingsChange& change) {
    const auto rowOf=[&](int first){
        const int row=id-first;
        return row>=0&&row<static_cast<int>(pluginPage.widgetRows.size())?row:-1;
    };
    const int place=rowOf(pluginWidgetPlace),show=rowOf(pluginWidgetShow),edit=rowOf(pluginWidgetEdit);
    const int row=place>=0?place:show>=0?show:edit;
    if(row<0)return false;
    if(safe)return true;
    const auto [plugin,widget]=pluginPage.widgetRows[static_cast<size_t>(row)];
    const auto placed=std::find_if(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),
        [&](const PluginWidgetPlacement& each){return each.plugin==plugin&&each.widget==widget;});
    if(edit>=0){
        pluginPage.editId=plugin;
        pluginPage.editWidget=widget;
        forgetPluginList(); // As for the settings of a plugin.
        buildTool();
        if(const auto control=GetDlgItem(settingsBody.window,setting+pluginValue))SetFocus(control);
        return true;
    }
    if(show>=0){
        if(placed!=cfg.pluginWidgets.end()){
            placed->visible=!placed->visible;
            if(!placed->visible)clearStack(*placed); // Shown again behind another one, it would seem to be missing.
            change.changed=true;
        }
    }else if(placed!=cfg.pluginWidgets.end()){
        cfg.pluginWidgets.erase(placed);
        change.changed=true;
    }else{
        const auto read=readPluginList(); // As it is declared now.
        for(const auto& result:*read)
            if(result.manifest&&result.manifest->id==plugin)if(const auto* declared=result.manifest->widget(widget)){
                if(cfg.pluginWidgets.size()>=pluginPlacementLimit){
                    MessageBoxW(tool,(L"デスクトップに置けるプラグインのウィジェットは "+
                        std::to_wstring(pluginPlacementLimit)+L" 個までです。").c_str(),L"プラグイン",MB_OK|MB_ICONINFORMATION);
                    return true;
                }
                addDeskWidget(plugin,*declared);
                change.changed=true;
                break;
            }
    }
    if(change.changed)widgetUi.deskPlugins.reset(); // A widget placed now takes its declaration as it is now.
    return true;
}

// Puts a widget on the primary display where no other widget is, going down from the top right.
void App::addDeskWidget(const std::wstring& plugin,const PluginWidget& widget) {
    const POINT spot=defaultWidgetSpot({widget.width,widget.height},cfg.pluginWidgets);
    cfg.pluginWidgets.push_back({plugin,widget.id,{},spot.x,spot.y,widget.width,widget.height,true,{}});
}
} // namespace dx
