// Adding a plugin from a package file and removing one, from the plugin page. Neither turns a plugin on:
// that stays the toggle and its question.
#include "app/app.h"
#include "plugins/plugin_package.h"

namespace dx {
namespace {
void say(HWND owner,const std::wstring& text,UINT icon) {
    MessageBoxW(owner,text.c_str(),L"プラグイン",MB_OK|icon);
}
}
// An editor left open for a plugin that is gone or replaced would keep the page from being refreshed.
void App::closePluginEditor(const std::wstring& id) {
    if(pluginEditId!=id)return;
    pluginEditId.clear();
    pluginEditWidget.clear();
}
void App::restorePlugins() {
    const auto profile=dataPath(),folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty())return;
    for(const auto& id:restorePluginPackages(folder,profile/L"plugin-staging"))
        log(L"Plugin folder put back after an interrupted update: "+id);
}

void App::addPluginPackage() {
    const auto profile=dataPath(),folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty())return;
    const auto path=selectFile(tool,L"Luardex プラグイン (*.luardex-plugin)\0*.luardex-plugin\0");
    if(path.empty()||exiting)return;
    std::wstring error;
    // Beside the plugin folder, so that putting it in place is a rename.
    const auto package=openPluginPackage(path,folder,profile/L"plugin-staging",error);
    if(!package){
        say(tool,L"追加できませんでした。\n\n"+error,MB_ICONWARNING);
        return;
    }
    const auto& id=package->manifest.id;
    if(std::find(cfg.plugins.begin(),cfg.plugins.end(),id)!=cfg.plugins.end()){
        say(tool,id+L"\n\n有効なプラグインは入れ替えられません。無効にしてから、もう一度追加してください。",MB_ICONINFORMATION);
        discardPluginPackage(*package);
        return;
    }
    const UINT icon=package->change==PluginChange::downgrade?MB_ICONWARNING:MB_ICONQUESTION;
    if(MessageBoxW(tool,describePluginPackage(*package).c_str(),L"プラグイン",MB_OKCANCEL|MB_DEFBUTTON2|icon)!=IDOK||
        exiting){
        discardPluginPackage(*package);
        return;
    }
    const bool added=installPluginPackage(*package,profile,error);
    discardPluginPackage(*package);
    if(!added){
        say(tool,L"追加できませんでした。\n\n"+error,MB_ICONWARNING);
        return;
    }
    closePluginEditor(id);
    pluginFilter.clear(); // The new one is listed even if it does not match.
    deskPlugins.reset();
    syncDeskWidgets();
    if(tool&&toolType==Tool::settings&&page==pluginsPage)buildTool();
}
void App::removePlugin(const std::wstring& id) {
    const auto profile=dataPath(),folder=pluginFolder();
    if(safe||exercise||!reviewAssets.empty()||folder.empty())return;
    if(std::find(cfg.plugins.begin(),cfg.plugins.end(),id)!=cfg.plugins.end())return;
    const auto question=id+L"\n\nこのプラグインのフォルダーと中のファイルを削除します。元に戻せません。\n"
        L"プラグインの設定とウィジェットの配置は残ります。\n\n削除しますか？";
    if(MessageBoxW(tool,question.c_str(),L"プラグイン",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK||exiting)return;
    std::wstring error;
    if(!uninstallPlugin(folder,profile/L"plugin-staging",profile,id,error))
        say(tool,L"削除できませんでした。\n\n"+error,MB_ICONWARNING);
    else closePluginEditor(id);
    deskPlugins.reset();
    syncDeskWidgets();
    if(tool&&toolType==Tool::settings&&page==pluginsPage)buildTool();
}
}
