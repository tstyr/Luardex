#include "app/app.h"

namespace dx {
void App::syncPlugins() {
    // Nothing is run in safe mode or a review run, and no thread exists until a plugin is turned on.
    const auto folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty())return;
    if(!plugins){
        if(cfg.plugins.empty())return;
        const HWND owner=bar;
        plugins=std::make_unique<PluginManager>(folder,[owner]{PostMessageW(owner,pluginsReady,0,0);},PluginLimits{},
            [](const std::wstring& id,const std::wstring& line){pluginLog(id+L": "+line);});
    }
    plugins->setEnabled(cfg.plugins);
}

void App::pluginsChanged() {
    if(!plugins)return;
    auto next=plugins->status();
    for(const auto& plugin:next)
        if(plugin.state==PluginState::failed&&std::find(pluginSeen.begin(),pluginSeen.end(),plugin)==pluginSeen.end())
            log(L"Plugin "+plugin.id+L" stopped: "+plugin.error);
    // The page shows states and reasons, not items: a plugin that redraws must not rebuild it.
    const bool states=!std::equal(next.begin(),next.end(),pluginSeen.begin(),pluginSeen.end(),
        [](const PluginStatus& a,const PluginStatus& b){return a.id==b.id&&a.state==b.state&&a.error==b.error;});
    pluginSeen=std::move(next);
    updatePluginItems();
    if(states&&tool&&toolType==Tool::settings&&page==pluginsPage)buildTool();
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
        buildTool();
        return true;
    }
    const int restartRow=id-pluginRestart;
    if(restartRow>=0&&restartRow<static_cast<int>(pluginRows.size())){
        if(!safe&&plugins)plugins->restart(pluginRows[static_cast<size_t>(restartRow)]);
        return true;
    }
    const int row=id-pluginToggle;
    if(row<0||row>=static_cast<int>(pluginRows.size()))return false;
    if(safe)return true;
    const auto target=pluginRows[static_cast<size_t>(row)]; // The page can be rebuilt while asking.
    if(!std::erase(cfg.plugins,target)){
        if(cfg.plugins.size()>=pluginMaxRunning){
            MessageBoxW(tool,(L"同時に有効にできるプラグインは "+std::to_wstring(pluginMaxRunning)+L" 個までです。").c_str(),
                L"プラグイン",MB_OK|MB_ICONINFORMATION);
            return true;
        }
        const auto question=target+L"\n\n有効にすると、このプログラムがあなたの権限で実行されます。\n有効にしますか？";
        if(MessageBoxW(tool,question.c_str(),L"プラグイン",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK)return true;
        if(exiting)return true;
        cfg.plugins.push_back(target);
    }
    change.effects.plugins=true;
    change.changed=true;
    return true;
}
} // namespace dx
