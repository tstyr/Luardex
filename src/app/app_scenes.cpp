// The scenes that the user saves (services/own_scene.h): applying one, going back once, and the clock.
#include "app/app.h"
#include "app/tool/settings_page_builder.h"

namespace dx {
void App::showOwnNote(std::wstring title,std::wstring text) {
    if(full||locked||requestedPanel!=Panel::closed&&requestedPanel!=Panel::fresh||layoutProfile(activeLayout).quiet)return;
    awayUi.card.reset();
    banner={};
    banner.notice.app=L"Luardex";
    banner.notice.title=std::move(title);
    banner.notice.body=std::move(text);
    bannerOwn=true;
    bannerArrival={};
    noticeUntil=ticks()+6000;
    showFreshPanel();
}

void App::applyScene(OwnScene to,bool tell) {
    if(safe||exiting||widgetUi.toolbar)return; // The widgets are being arranged now.
    lowerWidgets();
    const auto before=cfg;
    sceneBefore=captureOwnScene(cfg,uiText(L"切り替える前"));
    applyOwnScene(to,cfg);
    bool missed=false;
    if(!to.wallpaper.empty()&&!equal(to.wallpaper,sceneBefore->wallpaper)){
        std::error_code error;
        if(fs::exists(to.wallpaper,error))applyWallpaper(to.wallpaper,dropdown); // The panel's way: it asks nothing.
        else missed=true;
        missed|=!wallpaperNote.empty();
    }
    SettingsChange change;
    change.rebuild=tool&&toolType==Tool::settings&&!toolClosing;
    themeChanged(before,change);
    finishSettingsChange(0,change);
    sceneChanged();
    log(L"Own scene applied"+std::wstring(missed?L" without its wallpaper":L"")); // The name is the user's.
    if(missed)showOwnNote(to.name,uiText(L"壁紙が見つからず、今の壁紙を残しました"));
    else if(tell)showOwnNote(to.name,uiText(L"時刻に合わせて、シーンを切り替えました"));
}

void App::chooseOwnScene(size_t at) {
    if(at<cfg.ownScenes.size())applyScene(cfg.ownScenes[at],false);
}

void App::leaveOwnScene() {
    if(sceneBefore)applyScene(*sceneBefore,false); // Copied: the same step then leads back here.
}

// Once a second. What falls into a game, a lock or a sleep is made up for afterwards, by the latest one only.
void App::followSceneClock() {
    if(std::none_of(cfg.ownScenes.begin(),cfg.ownScenes.end(),[](const auto& each){return each.at>=0;})){sceneClock=0;return;}
    if(safe||full||locked||widgetUi.toolbar)return;
    SYSTEMTIME local{};
    FILETIME file{};
    GetLocalTime(&local);
    if(!SystemTimeToFileTime(&local,&file))return;
    const auto now=static_cast<long long>(((static_cast<unsigned long long>(file.dwHighDateTime)<<32)|file.dwLowDateTime)/600000000ull);
    const auto last=std::exchange(sceneClock,now);
    if(!last||last==now)return;
    if(const auto due=ownSceneDue(cfg.ownScenes,last,now))applyScene(cfg.ownScenes[*due],true);
}

void App::SettingsPageBuilder::ownScenes() {
    auto& scenes=app.cfg.ownScenes;
    group(L"自分のシーン");
    for(size_t i=0;i<scenes.size();++i){
        const int id=ownSceneSetting+static_cast<int>(i)*ownSceneStride;
        add(Kind::named,{label(scenes[i].name),action(L"切り替え",id+ownSceneUse),action(L"上書き",id+ownSceneWrite),
            action(L"削除",id+ownSceneDelete)});
        choice(L"切り替える時刻",scenes[i].at<0?app.uiText(L"決めない"):ownSceneTime(scenes[i].at),id+ownSceneWhen);
    }
    if(app.sceneBefore)command(L"切り替える前の状態",L"元に戻す",ownSceneBack);
    if(scenes.size()<ownSceneMost){
        const auto box=edit({},ownSceneNameField);
        if(box){
            SendMessageW(box,EM_SETLIMITTEXT,ownSceneNameMost,0);
            SendMessageW(box,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(app.uiText(L"シーンの名前").c_str()));
        }
        add(Kind::field,{box,action(L"今の状態を保存",ownSceneSave)});
    }
    footnote(L"カラーモード、アクセント、壁紙、Dock のピン、ウィジェットの配置を、名前を付けて 6 つまで保存します。"
        L"切り替えは、コントロールセンターと検索の「シーン」でもできます。音の出力先は変えません。");
}

bool App::handleSceneSettings(int id,SettingsChange& change) {
    auto& scenes=cfg.ownScenes;
    if(id==ownSceneBack){leaveOwnScene();return true;}
    if(id==ownSceneSave){
        const auto box=GetDlgItem(settingsBody.window,setting+ownSceneNameField);
        if(!box||scenes.size()>=ownSceneMost)return true;
        auto name=dx::ownSceneName(windowText(box));
        for(size_t number=scenes.size()+1;name.empty();++number){
            auto free=uiText(L"シーン")+L" "+std::to_wstring(number);
            if(std::none_of(scenes.begin(),scenes.end(),[&](const auto& each){return each.name==free;}))name=std::move(free);
        }
        if(std::any_of(scenes.begin(),scenes.end(),[&](const auto& each){return equal(each.name,name);})){
            MessageBoxW(tool,uiText(L"同じ名前のシーンがあります。別の名前を付けるか、そのシーンの「上書き」を選んでください。").c_str(),
                uiText(L"自分のシーン").c_str(),MB_OK|MB_ICONINFORMATION);
            SetFocus(box);
            return true;
        }
        scenes.push_back(captureOwnScene(cfg,std::move(name)));
        change.changed=true;
        sceneChanged();
        return true;
    }
    if(id<ownSceneSetting||id>=ownSceneSetting+static_cast<int>(ownSceneMost)*ownSceneStride)return false;
    const auto at=static_cast<size_t>((id-ownSceneSetting)/ownSceneStride);
    if(at>=scenes.size())return true;
    const auto sure=[&](const wchar_t* question){
        return MessageBoxW(tool,(scenes[at].name+L"\n\n"+uiText(question)).c_str(),uiText(L"自分のシーン").c_str(),
            MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)==IDOK&&at<scenes.size()&&!exiting;
    };
    switch((id-ownSceneSetting)%ownSceneStride){
    case ownSceneUse:chooseOwnScene(at);return true; // It finishes the change itself.
    case ownSceneWrite:
        if(!sure(L"このシーンを、今の状態で上書きしますか？"))return true;
        {
            const int when=scenes[at].at;
            scenes[at]=captureOwnScene(cfg,scenes[at].name);
            scenes[at].at=when;
        }
        change.changed=true;
        break;
    case ownSceneDelete:
        if(!sure(L"このシーンを削除しますか？"))return true;
        scenes.erase(scenes.begin()+static_cast<std::ptrdiff_t>(at));
        change.changed=true;
        break;
    case ownSceneWhen:{
        std::vector<SettingOption> options{{uiText(L"決めない"),-1}};
        for(int minute=0;minute<24*60;minute+=30)options.push_back({ownSceneTime(minute),minute});
        const int now=scenes[at].at;
        auto found=std::find_if(options.begin(),options.end(),[&](const auto& each){return each.value>=now;});
        if(found==options.end()||found->value!=now)found=options.insert(found,{ownSceneTime(now),now}); // From a file.
        const int selected=static_cast<int>(found-options.begin());
        openSettingChoices(id,std::move(options),selected);
        return true;
    }
    default:return true;
    }
    sceneChanged();
    return true;
}
} // namespace dx
