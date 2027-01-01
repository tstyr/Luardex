#include "app/app.h"
#include "app/saved_apps.h"
#include "app/tool/app_grid_shared.h"
#include "services/audio_endpoint.h"
#include <shobjidl.h>

namespace dx {
namespace {
std::wstring launcherDockPath(const AppItem& item) {
    if(item.kind!=AppKind::application||!fs::path(item.target).is_absolute())return {};
    auto file=fs::path(item.target);
    if(equal(file.extension().wstring(),L".lnk")){
        ComPtr<IShellLinkW> shortcut;
        ComPtr<IPersistFile> source;
        wchar_t destination[MAX_PATH]{};
        if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&shortcut)))||
            FAILED(shortcut.As(&source))||FAILED(source->Load(item.target.c_str(),STGM_READ))||
            FAILED(shortcut->GetPath(destination,MAX_PATH,nullptr,SLGP_RAWPATH)))return {};
        file=destination;
    }
    std::error_code error;
    return file.is_absolute()&&equal(file.extension().wstring(),L".exe")&&fs::is_regular_file(file,error)
        ?file.wstring():std::wstring{};
}
static_assert(paletteScenes.size()==layoutNames.size(),"the scenes of the palette are the layout profiles");
constexpr int recoveryPage=12; // "互換性・復旧", which has the diagnostics.
}

void App::openGridItem(size_t at) {
    if(toolClosing||at>=launcherUi.visibleGrid.size())return;
    const auto item=launcherUi.visibleGrid[at];
    if(item.kind==AppKind::folder)openGridFolder(item);
    else launchGridApp(item);
}

void App::openGridFolder(const AppItem& item) {
    const auto current=launcherUi.gridFolders.empty()?std::wstring{}:launcherUi.gridFolders.back().item.target;
    std::vector<GridFolder> opened{{item}};
    auto parent=item.group;
    if(!equal(parent,current)){
        std::lock_guard lock(index.mutex);
        while(!parent.empty()&&!equal(parent,current)){
            const auto found=std::find_if(index.menu.begin(),index.menu.end(),[&](const AppItem& entry){
                return entry.kind==AppKind::folder&&equal(entry.target,parent);
            });
            if(found==index.menu.end())break;
            opened.push_back({*found});
            parent=found->group;
        }
    }
    opened.back().parentOffset=launcherUi.gridOffset;
    opened.back().parentQuery=latestSearch;
    // The card of the folder grows from its tile; a folder that a search found, from the middle.
    std::optional<POINT> from;
    for(size_t slot=0;slot<launcherUi.visibleGrid.size()&&slot<launcherUi.gridButtons.size()&&!appSearch;++slot){
        RECT tile{};
        if(!equal(launcherUi.visibleGrid[slot].target,item.target)||!GetWindowRect(launcherUi.gridButtons[slot],&tile))continue;
        from=POINT{(tile.left+tile.right)/2,(tile.top+tile.bottom)/2};
        ScreenToClient(tool,&*from);
    }
    const bool swap=leaveScreenContent();
    beginGridFade();
    for(auto next=opened.rbegin();next!=opened.rend();++next)launcherUi.gridFolders.push_back(std::move(*next));
    showGridLocation(0,{});
    if(swap)enterScreenContent(1,ui::motion::folderScale,from,ui::motion::stage);
}

void App::launchGridApp(AppItem item) {
    if(toolClosing)return;
    if(item.kind==AppKind::plugin){
        // Only the plugin that offered the row is told its id. The app launches nothing for it.
        const auto* row=searchRow(item.target);
        if(row&&row->quickAction){
            // Copied: running it may rebuild the rows. The launcher stays, so that the row can say how it went.
            const auto plugin=row->plugin,action=row->id;
            runPluginQuickAction(plugin,action);
            refreshPluginSearch();
        }else if(row&&plugins&&plugins->activateSearch(row->plugin,row->id,row->generation))closeTool();
        return;
    }
    if(!launchTarget(item.target))return;
    if(item.kind==AppKind::settings||item.kind==AppKind::file){closeTool();return;}
    if(!launcherUi.usesRead&&!safe){
        launcherUi.uses=loadLauncherUsage(dataPath(),&launcherUi.usesFile);
        launcherUi.usesRead=launcherUi.usesFile!=LauncherUsageFile::unread;
    }
    if(item.kind==AppKind::application&&!safe&&reviewAssets.empty()){
        recordLauncherUse(launcherUi.uses,item.target,static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count()));
        // Written over a file that could not be read, this one opening would stand for all of them.
        if(!launcherUi.usesRead)log(L"The record of opened apps could not be read and was left as it is.");
        else if(!saveLauncherUsage(dataPath(),launcherUi.uses,launcherUi.usesFile==LauncherUsageFile::damaged))
            log(L"Could not save the record of opened apps.");
        else launcherUi.usesFile=LauncherUsageFile::read;
    }
    if(item.kind==AppKind::application){
        std::erase_if(recentApps,[&](const auto& prior){return sameTarget(prior,item.target);});
        recentApps.insert(recentApps.begin(),std::move(item));
        if(recentApps.size()>8)recentApps.pop_back();
    }
    closeTool();
}

void App::leaveGridFolder() {
    if(launcherUi.gridFolders.empty())return;
    const auto offset=launcherUi.gridFolders.back().parentOffset;
    auto query=std::move(launcherUi.gridFolders.back().parentQuery);
    const auto left=launcherUi.gridFolders.back().item.target;
    const bool swap=leaveScreenContent();
    beginGridFade();
    launcherUi.gridFolders.pop_back();
    showGridLocation(offset,std::move(query));
    if(!swap)return;
    // The card goes back to the tile that it came from.
    std::optional<POINT> to;
    for(size_t slot=0;slot<launcherUi.visibleGrid.size()&&slot<launcherUi.gridButtons.size()&&!appSearch;++slot){
        RECT tile{};
        if(!equal(launcherUi.visibleGrid[slot].target,left)||!GetWindowRect(launcherUi.gridButtons[slot],&tile))continue;
        to=POINT{(tile.left+tile.right)/2,(tile.top+tile.bottom)/2};
        ScreenToClient(tool,&*to);
    }
    enterScreenContent(ui::motion::folderScale,1,to,ui::motion::stageOut);
}

void App::launcherCommand(int id) {
    if(toolClosing)return;
    if(id==gridBackId){leaveGridFolder();return;}
    if(id==gridClearId){
        SetFocus(find);
        SetWindowTextW(find,L"");
        KillTimer(bar,searchTimer);
        fillResults();
        return;
    }
    if(id==gridModeId){
        cfg.launcherList=!cfg.launcherList;
        settingsChanged();
        beginGridFade();
        launcherUi.gridOffset=0;filterGrid();return;
    }
    if(id!=gridOptionsId)return;
    SurfaceMenu menu(palette().card);
    if(!menu)return;
    // One menu holds the order and what to show. The second does not apply inside a folder.
    constexpr UINT orderId=1,filterId=11;
    menu.heading(L"並び順");
    for(size_t i=0;i<orders.size();++i)
        menu.option(orderId+static_cast<UINT>(i),orders[i],i==static_cast<size_t>(launcherUi.gridOrder));
    if(launcherUi.gridFolders.empty()){
        menu.rule();
        menu.heading(L"表示する項目");
        for(size_t i=0;i<filters.size();++i)
            menu.option(filterId+static_cast<UINT>(i),filters[i],i==static_cast<size_t>(launcherUi.gridFilter));
    }
    RECT anchor{};GetWindowRect(GetDlgItem(tool,id),&anchor);
    launcherUi.gridMenuOpen=true;
    const auto command=static_cast<UINT>(TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTALIGN,
        anchor.right,anchor.bottom+lp(6),0,tool,nullptr));
    launcherUi.gridMenuOpen=false;
    if(!command||!tool||toolType!=Tool::apps)return;
    if(command>=filterId)launcherUi.gridFilter=static_cast<launcher::Filter>(command-filterId);
    else launcherUi.gridOrder=static_cast<launcher::Order>(command-orderId);
    const bool swap=leaveScreenContent();
    beginGridFade();
    launcherUi.gridOffset=0;
    filterGrid();
    if(swap)enterScreenContent(1,1,std::nullopt,ui::motion::change);
    InvalidateRect(GetDlgItem(tool,gridOptionsId),nullptr,FALSE);
}

// Opens a row of the action palette (app/tool/action_palette.h): a provider is written into the box as "@name ",
// where the text for it follows, and a command is run by what the settings and the panels do for the same thing.
// What was typed is used for nothing but finding the row, and is written to no log.
bool App::runPaletteRow(const AppItem& item) {
    if(item.kind!=AppKind::plugin)return false;
    const auto key=parsePaletteKey(item.target);
    if(key.kind==PaletteKeyKind::none)return false;
    // Not while an input method composes, and not for a row of a text that is no longer in the box.
    if(!tool||!find||toolClosing||composingLauncherText(find)||windowText(find)!=latestSearch)return true;
    // The launcher stays, with the caret after the text, and shows what the new text finds.
    const auto write=[&](const std::wstring& text){
        SetFocus(find);
        SetWindowTextW(find,text.c_str());
        SendMessageW(find,EM_SETSEL,text.size(),text.size());
        KillTimer(bar,searchTimer);
        fillResults();
    };
    if(key.kind==PaletteKeyKind::provider){write(L"@"+key.name+L" ");return true;}
    const auto* command=paletteCommandNamed(key.name);
    if(!command)return true;
    int choice=-1;
    for(size_t at=0;at<command->choiceCount;++at)if(command->choices[at].key==key.choice)choice=static_cast<int>(at);
    if(command->id==PaletteCommandId::scene&&key.choice.starts_with(paletteOwnScene)){
        const auto own=static_cast<size_t>(_wtoi(key.choice.c_str()+paletteOwnScene.size()));
        closeTool();
        chooseOwnScene(own);
        return true;
    }
    if(command->choiceCount&&choice<0){
        if(key.choice.empty())write(L"> "+std::wstring(command->aliases.front())+L" "); // Its values are listed next.
        return true;
    }
    const auto changed=[&](int id){
        SettingsChange change;
        change.changed=true;
        change.rebuild=false; // No settings page shows it.
        finishSettingsChange(id,change);
    };
    // A failure is told on the wallpaper panel, where the same command is: the launcher is no place for a message.
    const auto showWallpaperPath=[&](std::wstring path){
        applyWallpaper(path,dropdown);
        if(wallpaperNote.empty()){closeTool();return;}
        wallpaperNoteWaits=true;
        DestroyWindow(tool);
        setPanel(Panel::wallpaper);
    };
    switch(command->id){
    case PaletteCommandId::audioOutput:
        // As a route to a panel (openRoute): the launcher goes at once and is not left in front of it.
        DestroyWindow(tool);
        setPanel(Panel::control,0,ControlPage::output);
        break;
    case PaletteCommandId::mute:{
        float volume{};
        bool muted{};
        auto result=defaultVolume(volume,muted);
        if(SUCCEEDED(result)){
            const bool wanted=!muted;
            result=defaultVolume(volume,muted,nullptr,&wanted);
        }
        if(FAILED(result)){log(L"Palette could not switch the mute "+errorHex(result));break;} // The launcher stays.
        followVolume();
        closeTool();
        break;
    }
    case PaletteCommandId::wallpaperPause:
        if(!videoPlays())break; // The row says that nothing plays.
        closeTool();
        stopVideo();
        break;
    case PaletteCommandId::wallpaperResume:
        if(videoPlays())break; // The row says that it plays.
        if(!idleVideo().empty())showWallpaperPath(idleVideo());
        break;
    case PaletteCommandId::wallpaperNext:{
        const auto& offered=cfg.favorites.empty()?cfg.gallery:cfg.favorites;
        const auto* next=wallpaperAfter(offered,wallpaperShown(),unplayableVideos);
        if(!next){ // Every other one has failed. Their drive may be back by now, so they get another turn.
            unplayableVideos.clear();
            next=wallpaperAfter(offered,wallpaperShown(),unplayableVideos);
        }
        if(next)showWallpaperPath(*next);
        break;
    }
    case PaletteCommandId::scene:
        closeTool();
        chooseScene(static_cast<LayoutMode>(choice));
        break;
    case PaletteCommandId::privacy:
        togglePrivacyShield();
        syncWidgetShield();
        refreshPluginSearch(); // The row tells what it is now.
        break;
    case PaletteCommandId::theme:{
        const bool light=command->choices[choice].key==L"toggle"?!lightTheme():command->choices[choice].key==L"light";
        closeTool();
        cfg.systemTheme=false;
        cfg.light=light;
        material();
        changed(light?8:9);
        break;
    }
    case PaletteCommandId::pluginStore:
        showPluginStore(); // The launcher goes at once, as for the settings. Where there is no store, they open instead.
        break;
    case PaletteCommandId::widgetArrange:startWidgetArrange();break; // It closes the launcher where it can begin.
    case PaletteCommandId::widgetRaise:
        closeTool();
        toggleRaisedWidgets();
        break;
    case PaletteCommandId::settings:showTool(Tool::settings);break;
    case PaletteCommandId::restoreTaskbar:
        closeTool();
        taskbar(false,true); // As "一時表示" of the settings.
        break;
    case PaletteCommandId::diagnostics:
        page=recoveryPage;
        showTool(Tool::settings);
        break;
    }
    return true;
}

bool App::contextFile(HWND button,POINT position,AppItem file) {
    const auto folder=fs::path(file.target).parent_path();
    SurfaceMenu menu(palette().card);
    if(!menu)return true;
    menu.add(1,L"開く");
    if(folder.is_absolute())menu.add(2,L"ファイルの場所を開く");
    if(position.x==-1&&position.y==-1){
        RECT bounds{};
        GetWindowRect(button,&bounds);
        position={bounds.left,bounds.bottom};
    }
    launcherUi.gridMenuOpen=true;
    const auto command=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY,position.x,position.y,0,tool,nullptr);
    launcherUi.gridMenuOpen=false;
    if(!tool||toolType==Tool::settings||toolClosing)return true;
    if(command==1)launchGridApp(std::move(file));
    if(command==2&&launchTarget(folder.wstring()))closeTool();
    return true;
}

bool App::contextLauncher(HWND button,POINT position) {
    if(!tool||toolClosing||!button)return false;
    const auto parent=GetParent(button);
    // While pictures move on the whole screen, the tiles are not the ones that are seen: no menu for them, also
    // from the keyboard. Answered as handled, or the window would be asked once more for its own menu.
    if(launcherScreen()&&parent==launcherUi.gridViewport&&(launcherUi.pageSlide.active||launcherUi.screenSwap.active)){stopScreenMotion(true);return true;}
    const int id=GetDlgCtrlID(button);
    const AppItem* entry=nullptr;
    if(parent==launcherUi.gridViewport&&id>=gridItemId&&static_cast<size_t>(id-gridItemId)<launcherUi.visibleGrid.size())
        entry=&launcherUi.visibleGrid[id-gridItemId];
    else if(button==toolList&&searchVisible()&&!composingLauncherText(find)&&windowText(find)==latestSearch){
        auto row=SendMessageW(toolList,LB_GETCURSEL,0,0);
        if(position.x!=-1||position.y!=-1){
            auto client=position;
            ScreenToClient(toolList,&client);
            const auto hit=SendMessageW(toolList,LB_ITEMFROMPOINT,0,MAKELPARAM(client.x,client.y));
            RECT bounds{};
            row=LOWORD(hit);
            if(HIWORD(hit)||SendMessageW(toolList,LB_GETITEMRECT,row,reinterpret_cast<LPARAM>(&bounds))==LB_ERR||
                !PtInRect(&bounds,client))return false;
        }else if(row>=0){
            RECT bounds{};
            if(SendMessageW(toolList,LB_GETITEMRECT,row,reinterpret_cast<LPARAM>(&bounds))!=LB_ERR){
                position={bounds.left,bounds.bottom};
                ClientToScreen(toolList,&position);
            }
        }
        if(row>=0&&static_cast<size_t>(row)<results.size())entry=&results[row];
    }
    if(entry&&entry->kind==AppKind::file)return contextFile(button,position,*entry);
    if(!entry||entry->kind!=AppKind::application)return false;
    const auto app=*entry;
    const auto dockPath=launcherDockPath(app); // Resolve the Shell link before reading either list.
    const auto favorite=std::find_if(cfg.launcherFavorites.begin(),cfg.launcherFavorites.end(),
        [&](const auto& target){return equal(target,app.target);});
    const bool saved=favorite!=cfg.launcherFavorites.end();
    const bool earlier=saved&&favorite!=cfg.launcherFavorites.begin();
    const bool later=saved&&std::next(favorite)!=cfg.launcherFavorites.end();
    const bool pinned=dockPinned(dockPath);
    std::error_code error;
    const auto parentPath=fs::path(app.target).parent_path();
    const bool canBrowse=parentPath.is_absolute()&&fs::is_directory(parentPath,error);
    SurfaceMenu menu(palette().card);
    if(!menu)return true;
    menu.add(1,L"開く");
    menu.add(2,saved?L"お気に入りから削除":L"お気に入りに追加",saved||cfg.launcherFavorites.size()<128);
    if(!dockPath.empty())menu.add(3,pinned?L"Dock から外す":L"Dock に追加",pinned||cfg.pins.size()<24);
    if(canBrowse)menu.add(4,L"ファイルの場所を開く");
    if(saved){
        menu.rule();
        menu.add(5,L"お気に入り順で前に移動",earlier);
        menu.add(6,L"お気に入り順で後に移動",later);
    }
    if(position.x==-1&&position.y==-1){
        RECT bounds{};
        GetWindowRect(button,&bounds);
        position={bounds.left,bounds.bottom};
    }
    launcherUi.gridMenuOpen=true;
    const auto command=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY,position.x,position.y,0,tool,nullptr);
    launcherUi.gridMenuOpen=false;
    if(!tool||toolType==Tool::settings||toolClosing)return true;
    if(command==1)launchGridApp(app);
    if(command==4&&canBrowse)launchTarget(parentPath.wstring());
    bool changed=false;
    if(command==2)changed=changeSavedApp(cfg.launcherFavorites,app.target,128,saved?SavedAppChange::remove:SavedAppChange::add);
    if(command==3&&!dockPath.empty()){
        changed=changeSavedApp(cfg.pins,dockPath,24,pinned?SavedAppChange::remove:SavedAppChange::add);
        if(changed)refreshWindows();
    }
    if((command==5||command==6)&&saved)
        changed=changeSavedApp(cfg.launcherFavorites,app.target,128,command==5?SavedAppChange::earlier:SavedAppChange::later);
    if(changed){
        settingsChanged();
        if(command!=3)beginGridFade();
        fillResults();
    }
    return true;
}
}
