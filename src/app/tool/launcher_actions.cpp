#include "app/app.h"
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
}

bool App::contextFile(HWND button,POINT position,AppItem file) {
    const auto folder=fs::path(file.target).parent_path();
    const auto menu=CreatePopupMenu();
    if(!menu)return true;
    AppendMenuW(menu,MF_STRING,1,L"開く");
    if(folder.is_absolute())AppendMenuW(menu,MF_STRING,2,L"ファイルの場所を開く");
    if(position.x==-1&&position.y==-1){
        RECT bounds{};
        GetWindowRect(button,&bounds);
        position={bounds.left,bounds.bottom};
    }
    gridMenuOpen=true;
    const auto command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,position.x,position.y,0,tool,nullptr);
    gridMenuOpen=false;
    DestroyMenu(menu);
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
    if(launcherScreen()&&parent==gridViewport&&(pageSlide.active||screenSwap.active)){stopScreenMotion(true);return true;}
    const int id=GetDlgCtrlID(button);
    const AppItem* entry=nullptr;
    if(parent==gridViewport&&id>=gridItemId&&static_cast<size_t>(id-gridItemId)<visibleGrid.size())
        entry=&visibleGrid[id-gridItemId];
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
    const auto favorite=std::find_if(cfg.launcherFavorites.begin(),cfg.launcherFavorites.end(),
        [&](const auto& target){return equal(target,app.target);});
    const bool saved=favorite!=cfg.launcherFavorites.end();
    const auto dockPath=launcherDockPath(app);
    const auto pin=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,dockPath);});
    const bool pinned=pin!=cfg.pins.end();
    std::error_code error;
    const auto parentPath=fs::path(app.target).parent_path();
    const bool canBrowse=parentPath.is_absolute()&&fs::is_directory(parentPath,error);
    const auto menu=CreatePopupMenu();
    if(!menu)return true;
    AppendMenuW(menu,MF_STRING,1,L"開く");
    AppendMenuW(menu,MF_STRING|(saved||cfg.launcherFavorites.size()<128?0:MF_GRAYED),2,
        saved?L"お気に入りから削除":L"お気に入りに追加");
    if(!dockPath.empty())AppendMenuW(menu,MF_STRING|(pinned||cfg.pins.size()<24?0:MF_GRAYED),3,
        pinned?L"Dock から外す":L"Dock に追加");
    if(canBrowse)AppendMenuW(menu,MF_STRING,4,L"ファイルの場所を開く");
    if(saved){
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING|(favorite==cfg.launcherFavorites.begin()?MF_GRAYED:0),5,L"お気に入り順で前に移動");
        AppendMenuW(menu,MF_STRING|(std::next(favorite)==cfg.launcherFavorites.end()?MF_GRAYED:0),6,L"お気に入り順で後に移動");
    }
    if(position.x==-1&&position.y==-1){
        RECT bounds{};
        GetWindowRect(button,&bounds);
        position={bounds.left,bounds.bottom};
    }
    gridMenuOpen=true;
    const auto command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,position.x,position.y,0,tool,nullptr);
    gridMenuOpen=false;
    DestroyMenu(menu);
    if(!tool||toolType==Tool::settings||toolClosing)return true;
    if(command==1)launchGridApp(app);
    if(command==4&&canBrowse)launchTarget(parentPath.wstring());
    if(command==2){
        if(saved)std::erase_if(cfg.launcherFavorites,[&](const auto& target){return equal(target,app.target);});
        else if(cfg.launcherFavorites.size()<128)cfg.launcherFavorites.push_back(app.target);
    }
    if(command==3&&!dockPath.empty()){
        if(pinned)std::erase_if(cfg.pins,[&](const auto& target){return equal(target,dockPath);});
        else if(cfg.pins.size()<24)cfg.pins.push_back(dockPath);
        refreshWindows();
    }
    if((command==5||command==6)&&saved){
        const auto found=std::find_if(cfg.launcherFavorites.begin(),cfg.launcherFavorites.end(),
            [&](const auto& target){return equal(target,app.target);});
        if(found!=cfg.launcherFavorites.end()){
            if(command==5&&found!=cfg.launcherFavorites.begin())std::iter_swap(found,std::prev(found));
            if(command==6&&std::next(found)!=cfg.launcherFavorites.end())std::iter_swap(found,std::next(found));
        }
    }
    if(command==2||command==3||command==5||command==6){
        dirtyConfig=true;
        SetTimer(bar,saveTimer,350,nullptr);
        if(command!=3)beginGridFade();
        fillResults();
    }
    return true;
}
}
