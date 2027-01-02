#include "app/app.h"
#include "app/tool/settings_choices.h"
#include "app/tool/settings_paint.h"
#include "graphics/control_input.h"
#include <fstream>

namespace dx {
namespace {
constexpr int recolorFade=220;
// The summary of a theme pack names the accents as the appearance page does.
static_assert(std::equal(accentChoices.begin(),accentChoices.end(),themeTintNames.begin(),themeTintNames.end(),
    [](const wchar_t* shown,std::wstring_view named){return std::wstring_view(shown)==named;}));
constexpr wchar_t themeExtension[]=L".luardex-theme",deskExtension[]=L".luardex-desk";
// One byte more than a pack may have: a larger file is known as such without being read.
bool readPackFile(const std::wstring& path,std::string& bytes) {
    bytes.assign(themePackMostBytes+1,'\0');
    std::ifstream file(fs::path(path),std::ios::binary);
    if(file)file.read(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    if(!file.is_open()||file.bad()||!file.gcount())return false;
    bytes.resize(static_cast<size_t>(file.gcount()));
    return true;
}

// A pair is offered only while both of its faces are installed; the others are drawn with Segoe UI if missing.
std::vector<std::wstring> recommendedFaces() {
    std::vector<std::wstring> faces;
    for(const std::wstring_view name:fontChoices)
        if(name!=ui::robotoNoto.name||ui::installedPair(name))faces.emplace_back(name);
    return faces;
}
}

void App::settingsCommand(int id,int event) {
    // Windows has just drawn its own pale hint into a field that became empty; the one of the app goes over it.
    if(const auto field=event!=EN_CHANGE?nullptr:id==90?find:id==pluginFilterField?pluginFilterEdit:nullptr;
        field&&!GetWindowTextLengthW(field))InvalidateRect(field,nullptr,FALSE);
    if(id==pluginFilterField&&event==EN_CHANGE&&pluginFilterEdit)pluginPage.filterDraft=windowText(pluginFilterEdit);
    if(id==90&&event==EN_CHANGE){
        if(toolType==Tool::settings)SetTimer(bar,searchTimer,125,nullptr);
        // At once, but only once for keys that arrive together. The end of a composition starts it as well.
        else if(!toolClosing&&!composingLauncherText(find))SetTimer(bar,searchTimer,1,nullptr);
        return;
    }
    if(id==98&&buttonPressed(event)){closeTool();return;}
    if(id>=100&&id<100+galleryPageSize&&buttonPressed(event)&&toolType==Tool::settings&&page==4){
        const int at=id-100;
        if(static_cast<size_t>(at)<galleryDisplayed.size()){
            if(galleryChoice==at)applyWallpaper(std::wstring(galleryDisplayed[at]),tool);
            else {galleryChoice=at;refreshGalleryIcons();}
        }
        return;
    }
    if(id==91&&toolType!=Tool::settings){
        if(event==LBN_SELCHANGE)searchSelectionExplicit=true;
        return;
    }
    if(toolType!=Tool::settings)return;
    if(id==93&&event==LBN_DBLCLK&&toolList){
        auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<cfg.gallery.size())applyWallpaper(std::wstring(cfg.gallery[at]),tool);
        return;
    }
    // 90-93 are the search box and the lists, whose codes reuse the button ones.
    if((id>=90&&id<=93)||!buttonPressed(event))return;
    // A toggle's page is rebuilt after it changes, so its knob slides from the state it had here.
    const int wasToggle=settingToggleState(id);
    if(page==aboutPage&&id>=updateFirstSetting&&id<=updateLastSetting){updateCommand(id,wasToggle);return;}
    if(page==launcherPage&&id>=launcherDensitySetting&&id<=launcherStyleSetting){
        std::vector<SettingOption> options;
        const auto offer=[&](const auto& names){
            for(const auto name:names)options.push_back({name,static_cast<int>(options.size())});
        };
        if(id==launcherDensitySetting)offer(launcher::densityNames);
        else if(id==launcherOrderSetting)offer(launcher::orderNames);
        else if(id==launcherStyleSetting)offer(launcher::styleNames);
        else offer(launcher::positionNames);
        openSettingChoices(id,std::move(options),id==launcherDensitySetting?cfg.launcherDensity:
            id==launcherOrderSetting?cfg.launcherOrder:id==launcherStyleSetting?cfg.launcherStyle:cfg.launcherPosition);
        return;
    }
    if(page==launcherPage&&id>=launcherListSetting&&id<=launcherForgetSetting){
        if(id==launcherForgetSetting){forgetLauncherUses();return;}
        if(id==launcherFavoritesSetting){
            showTool(Tool::apps);
            if(tool&&toolType==Tool::apps){
                launcherUi.gridFilter=launcher::Filter::favorites;
                launcherUi.gridOrder=launcher::Order::favorites;
                filterGrid();
            }
            return;
        }
        if(id==launcherListSetting)cfg.launcherList=!cfg.launcherList;
        if(id==launcherRecentSetting)cfg.launcherRecent=!cfg.launcherRecent;
        if(id==launcherPinnedSetting)cfg.launcherPinned=!cfg.launcherPinned;
        if(id==launcherFrequentSetting)cfg.launcherFrequent=!cfg.launcherFrequent;
        if(id==launcherAllSetting)cfg.launcherAll=!cfg.launcherAll;
        if(id==launcherMotionSetting)cfg.launcherMotion=!cfg.launcherMotion;
        if(id==launcherSmoothSetting)cfg.launcherSmooth=!cfg.launcherSmooth;
        settingsChanged();
        if(!updateSettingToggle(id,wasToggle)){buildTool();slideSettingToggle(id,wasToggle);}
        return;
    }
    if(page==debugPage&&id==debugHideSetting){
        if(debugMenuShown())toggleDebugMenu();
        return;
    }
    if(page==debugPage&&id==debugAnimationSetting){showDebugAnimation();return;}
    if(page==debugPage&&id==debugComponentsSetting){showDebugComponents();return;}
    if(page==debugPage&&id==debugViewsSetting){showDebugViews();return;}
    if(page==debugPage&&id==debugAppearanceSetting){showDebugAppearance();return;}
    if(page==3&&id==dockIndicatorSetting){
        cfg.dockIndicator=!cfg.dockIndicator;
        settingsChanged();
        if(!updateSettingToggle(id,wasToggle)){buildTool();slideSettingToggle(id,wasToggle);}
        layoutDockIndicator();
        return;
    }
    SettingsChange change;
    const bool handled=handleGeneralSettings(id,change)||
        handleSceneSettings(id,change)||
        handleSetupSettings(id)||
        handleAppearanceSettings(id,change)||
        handleBarSettings(id,change)||
        handleDockSettings(id,change)||
        handleWallpaperSettings(id,change)||
        handleWidgetsSettings(id,change)||
        handleNotificationsSettings(id,change)||
        handleWeatherSettings(id,change)||
        handleRecoverySettings(id,change)||
        handlePluginSettings(id,change);
    if(handled&&change.changed){
        // Confirmation, Explorer recovery and controls that change the theme have their own paths.
        const bool updated=id!=28&&id!=58&&page!=pluginsPage&&updateSettingToggle(id,wasToggle);
        if(updated)change.rebuild=false; // No other toggle adds, removes or renames a row.
        finishSettingsChange(id,change);
        if(!updated)slideSettingToggle(id,wasToggle);
    }
}

int App::settingToggleState(int id) const {
    const auto control=settingsBody.window?GetDlgItem(settingsBody.window,setting+id):nullptr;
    if(!control||!GetPropW(control,L"DesktopExtension.SettingToggle"))return -1;
    return GetPropW(control,L"DesktopExtension.SettingOn")?1:0;
}

bool App::updateSettingToggle(int id,int was) {
    if(was<0||settingToggleState(id)!=was)return false;
    const auto control=GetDlgItem(settingsBody.window,setting+id);
    const bool enabled=was==0;
    if(enabled){
        if(!SetPropW(control,L"DesktopExtension.SettingOn",reinterpret_cast<HANDLE>(1)))return false;
    }else RemovePropW(control,L"DesktopExtension.SettingOn");
    auto label=windowText(control);
    const auto suffix=uiText(was?L" オン":L" オフ");
    if(label.ends_with(suffix)){
        label.resize(label.size()-suffix.size());
        label+=uiText(enabled?L" オン":L" オフ");
        // SetWindowTextW would draw the knob where it is going to, before its slide starts.
        storeControlText(control,label.c_str());
    }
    NotifyWinEvent(EVENT_OBJECT_STATECHANGE,control,OBJID_CLIENT,CHILDID_SELF);
    slideSettingToggle(id,was,true);
    return true;
}

void App::slideSettingToggle(int id,int was,bool immediate) {
    const int now=settingToggleState(id);
    if(was<0||now<0||was==now)return;
    if(animationsEnabled()){
        // A slide under way on this toggle turns from where it is.
        const auto clock=ticks();
        const double from=toggleSlide.start&&toggleSlide.id==id?
            ui::segmentPosition(toggleSlide.from,toggleSlide.to,clock-toggleSlide.start):was;
        toggleSlide={id,from,now,0};
        const auto interval=std::max(8u,1000u/std::max(60u,displayHz));
        if(SetTimer(bar,toggleTimer,interval,nullptr))toggleSlide.start=clock-(immediate?interval:0);
        animateToggle();
    }else{
        KillTimer(bar,toggleTimer);
        toggleSlide={};
    }
    if(immediate){
        const auto control=GetDlgItem(settingsBody.window,setting+id);
        RedrawWindow(control,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        GdiFlush();
    }
}

void App::animateToggle() {
    const auto control=toggleSlide.start&&settingsBody.window?GetDlgItem(settingsBody.window,setting+toggleSlide.id):nullptr;
    if(!control||!IsWindowVisible(control)){KillTimer(bar,toggleTimer);toggleSlide={};return;}
    // The last repaint still reads the slide, which then ends on the state the control already has.
    const bool done=motionSince(toggleSlide.start)>=ui::segmentSlideMs;
    InvalidateRect(control,nullptr,FALSE);
    if(done){KillTimer(bar,toggleTimer);toggleSlide={};}
}

bool App::handleGeneralSettings(int id,SettingsChange& change) {
    switch(id){
    case languageChoiceSetting:
        openSettingChoices(id,{{L"日本語",0},{L"English",1}},cfg.englishInterface?1:0);
        return true;
    case 1:showTool(Tool::search);return true;
    case 2:showTool(Tool::apps);return true;
    case layoutFirstSetting:{
        std::vector<SettingOption> options;
        for(const auto name:layoutNames)options.push_back({std::wstring(name),static_cast<int>(options.size())});
        openSettingChoices(id,std::move(options),cfg.layoutMode);
        return true;
    }
    case autoSceneSetting:cfg.autoScene=!cfg.autoScene;change.changed=true;break;
    case layoutExportSetting:{
        const auto path=selectFile(tool,L"Luardex レイアウト\0*.json\0",true);
        if(!path.empty()&&!cfg.exportLayout(path))
            MessageBoxW(tool,L"プロファイルを書き出せませんでした。",L"レイアウト",MB_OK|MB_ICONWARNING);
        return true;
    }
    case layoutImportSetting:{
        const auto path=selectFile(tool,L"Luardex レイアウト\0*.json\0");
        if(path.empty())return true;
        const auto mode=Config::importLayout(path);
        if(!mode){MessageBoxW(tool,L"プロファイルを読み込めませんでした。",L"レイアウト",MB_OK|MB_ICONWARNING);return true;}
        cfg.layoutMode=*mode;
        change.changed=true;
        break;
    }
    case layoutRuleApply:case layoutRuleApply+1:case layoutRuleApply+2:{
        const auto index=id-layoutRuleApply;
        const auto edit=GetDlgItem(settingsBody.window,setting+layoutRuleFirst+index);
        if(!edit)return true;
        auto name=windowText(edit);
        const auto from=name.find_first_not_of(L" \t");
        name=from==std::wstring::npos?std::wstring{}:name.substr(from,name.find_last_not_of(L" \t")-from+1);
        if(!name.empty()&&(name.size()<5||name.find_first_of(L"\\/:*?\"<>|")!=std::wstring::npos||
            !equal(name.substr(name.size()-4),L".exe"))){
            MessageBoxW(tool,L"game.exe のように、実行ファイルの名前を入力してください。",L"アプリ別レイアウト",MB_OK|MB_ICONWARNING);
            SetFocus(edit);
            return true;
        }
        for(auto& existing:cfg.layoutApps)if(equal(existing,name))existing.clear();
        cfg.layoutApps[index]=std::move(name);
        change.changed=true;
        break;
    }
    case 3:{
        auto path=selectFile(tool,L"Luardex 設定\0*.json\0",true);
        if(!path.empty()&&!cfg.exportTo(path,false))MessageBoxW(tool,L"設定を書き出せませんでした。",L"設定",MB_OK|MB_ICONWARNING);
        return true;
    }
    case 4:case 5:{
        Config next;
        if(id==4){
            auto path=selectFile(tool,L"Luardex 設定\0*.json\0");
            if(path.empty())return true;
            if(!Config::importFrom(path,next,true)){
                MessageBoxW(tool,L"設定ファイルを読み込めませんでした。",L"設定",MB_OK|MB_ICONWARNING);return true;
            }
            if(MessageBoxW(tool,L"現在の機能設定と外観を、選んだファイルの内容で置き換えます。"
                L"現在の設定を別に保存するには、先にエクスポートしてください。",L"設定をインポート",
                MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDOK)return true;
            next.logIgnored();
        }else if(MessageBoxW(tool,L"機能設定と外観を初期化します。壁紙の原本は保持されます。",L"初期化",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return true;
        // Stopping persistence deletes the saved history: confirm as toggle 46 does, otherwise keep saving.
        if(services&&configEffects(cfg,next).eraseHistory&&
            MessageBoxW(tool,L"保存した通知履歴を削除しますか？\n「キャンセル」の場合は永続履歴の保存を続けます。",L"永続履歴",
                MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDOK)next.persistNotices=true;
        // Safe mode never autosaves, nor does a run beside the settings of a newer version, so an explicit
        // replacement (docs/recovery.md) is written here.
        const bool newer=settingsSave.unread.newer;
        const bool write=(safe||newer)&&!exercise&&reviewAssets.empty();
        const auto file=dataPath()/L"settings.json";
        // A reset turns every plugin off; an import keeps this PC's choice (the stored one in safe mode). What the user
        // stopped handing to plugins survives both.
        keepPluginStops(cfg,next);
        if(id==4)keepPluginChoice(cfg,next);
        if(write){
            const auto saved=Config::stored(file);
            keepSavedHistory(saved,next);
            keepPluginStops(saved,next);
            // What was stopped since then is only in the newer file, so no plugin starts by the older one.
            if(id==4&&!newer)keepPluginChoice(saved,next);
        }
        if(exiting)return true;
        firstRunSetup=false;
        // The debug menu is a developer's state, not a feature or the look: neither a reset nor a file changes it.
        next.debugMenu=cfg.debugMenu;
        change.effects=configEffects(cfg,next);cfg=std::move(next);change.changed=true;
        deskUndo.reset();
        themeUndo.reset(); // What a pack changed is no longer what there is to go back to.
        syncTrayApps();
        if(write){
            if(cfg.replaceFile(file))settingsSave.unread.newer=false; // It has been set aside.
            else MessageBoxW(tool,L"設定を保存できませんでした。",L"設定",MB_OK|MB_ICONWARNING);
        }
        if(services){
            if(change.effects.history)services->persistHistory(cfg.persistNotices);
            if(change.effects.notifications){
                if(cfg.notificationAccess)services->requestNotifications();
                else services->stopNotifications();
            }
        }
        if(!safe)refreshWallpaperTint();
        material();
        videoTrial.end(); // What was chosen before the replacement is nothing to go back to.
        wallpaperNote.clear();
        if(!safe||cfg.video.empty())startVideo(cfg.video);
        // Reset leaves the standard taskbar visible; only an imported file newly hides it.
        if(id==5||!cfg.hideTaskbar)taskbar(false);
        else if(change.effects.hideTaskbar)taskbar(true);
        break;
    }
    default:return false;
    }
    return true;
}

bool App::handleAppearanceSettings(int id,SettingsChange& change) {
    switch(id){
    case 6:case 7:
        beginToolFade(recolorFade);cfg.glass=id==6;material();change.changed=true;
        change.rebuild=updateSettingsSelection({{6,cfg.glass},{7,!cfg.glass}});
        break;
    case 8:case 9:case 57:
        beginToolFade(recolorFade);cfg.systemTheme=id==57;if(id!=57)cfg.light=id==8;material();change.changed=true;
        change.rebuild=updateSettingsSelection({{8,!cfg.systemTheme&&cfg.light},{9,!cfg.systemTheme&&!cfg.light},{57,cfg.systemTheme}});
        break;
    case 10:cfg.reduceMotion=!cfg.reduceMotion;change.changed=true;break;
    case remoteMotionSetting:cfg.remoteMotion=!cfg.remoteMotion;change.changed=true;break;
    case appearanceScaleChoice:{
        std::vector<int> values(scaleChoices.begin(),scaleChoices.end());
        const auto current=std::lower_bound(values.begin(),values.end(),cfg.uiScale);
        const int selected=static_cast<int>(current-values.begin());
        if(current==values.end()||*current!=cfg.uiScale)values.insert(current,cfg.uiScale);
        std::vector<SettingOption> options;
        for(const auto value:values)options.push_back({std::to_wstring(value)+L"%",value});
        openSettingChoices(id,std::move(options),selected);
        break;
    }
    case 48:cfg.corner=cfg.corner>=28?16:cfg.corner+3;change.changed=true;break;
    case 49:cfg.spacing=cfg.spacing>=16?6:cfg.spacing+2;change.changed=true;break;
    case 50:beginToolFade(recolorFade);cfg.surfaceOpacity=cfg.surfaceOpacity>=97?80:cfg.surfaceOpacity+5;material();change.changed=true;break;
    case appearanceAccentChoice:{
        std::vector<SettingOption> options;
        for(size_t i=0;i<accentChoices.size();++i)
            options.push_back({accentChoices[i],static_cast<int>(i)});
        openSettingChoices(id,std::move(options),cfg.tint);
        break;
    }
    case appearanceFontChoice:{
        // Installed faces are listed only when asked for, from the last row.
        const std::wstring_view face=cfg.face.empty()?std::wstring_view(fontChoices.front()):cfg.face;
        int selected{};
        auto options=fontOptions(face,recommendedFaces(),true,selected);
        openSettingChoices(id,std::move(options),selected);
        break;
    }
    case 58:
        beginToolFade(recolorFade);
        cfg.wallAccent=!cfg.wallAccent;
        if(cfg.wallAccent)refreshWallpaperTint();
        material();change.changed=true;break;
    case ambientMediaSetting:
        cfg.ambientMedia=!cfg.ambientMedia;
        updateAmbientAccent();
        change.changed=true;break;
    case themeExportSetting:exportTheme();break;
    case themeImportSetting:importTheme(change);break;
    case themeUndoSetting:undoTheme(change);break;
    case deskExportSetting:exportDesk();return true;
    case deskImportSetting:importDesk(change);break;
    case deskUndoSetting:undoDesk(change);break;
    default:return false;
    }
    return true;
}

void App::exportTheme() {
    auto path=selectFile(tool,L"Luardex テーマ (*.luardex-theme)\0*.luardex-theme\0JSON (*.json)\0*.json\0",true,themeExtension+1);
    if(path.empty()||exiting)return;
    // The dialog adds the ending only to a name without a dot, and older ones cut it to three letters. A file with
    // another ending would not be found again when a theme is read.
    if(const auto ending=fs::path(path).extension().wstring();!equal(ending,themeExtension)&&!equal(ending,L".json")){
        path+=themeExtension;
        if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES&&MessageBoxW(tool,(filename(path)+
            L" は既にあります。置き換えますか？").c_str(),L"テーマパック",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK)return;
    }
    // Named as the file, which is the one name the user has just given. Nothing else of this PC goes in, and of the
    // settings only what exportThemePack() lists.
    auto pack=exportThemePack(cfg,{fs::path(path).stem().wstring(),{},{}});
    pack.light=lightTheme(); // What is on screen, also while the settings follow Windows.
    if(!atomicWrite(path,serializeThemePack(pack),false))
        MessageBoxW(tool,L"テーマを書き出せませんでした。",L"テーマパック",MB_OK|MB_ICONWARNING);
}

void App::importTheme(SettingsChange& change) {
    const auto path=selectFile(tool,L"Luardex テーマ (*.luardex-theme;*.json)\0*.luardex-theme;*.json\0");
    if(path.empty())return;
    const auto refuse=[&](const wchar_t* why){MessageBoxW(tool,why,L"テーマパック",MB_OK|MB_ICONWARNING);};
    std::string bytes;
    if(!readPackFile(path,bytes)){refuse(L"テーマのファイルを読み込めませんでした。");return;}
    ThemePackError why{};
    const auto pack=parseThemePack(bytes,&why);
    if(!pack){
        refuse(why==ThemePackError::tooLarge?L"ファイルが大きすぎます。テーマパックは 64 KiB までです。":
            why==ThemePackError::version?L"Luardex のテーマパックではないか、この版では読めない形式です。":
            why==ThemePackError::text?L"名前や説明に、表示できない文字か長すぎる文字列があります。このテーマは読み込みません。":
            L"テーマのファイルが壊れているか、形式が正しくありません。");
        return;
    }
    if(themePackEmpty(*pack)){refuse(L"このファイルには、この版で使える外観の設定がありません。");return;}
    const auto question=describeThemePack(*pack)+L"\n\nこのテーマを適用しますか？ 適用したあとは「元に戻す」で戻せます。";
    if(MessageBoxW(tool,question.c_str(),L"テーマパックを読み込む",MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDOK||exiting)return;
    const auto before=cfg;
    // One step back, to the settings as they are now: also when another pack was applied before this one.
    themeUndo=applyThemePack(cfg,*pack);
    deskUndo.reset();
    themeChanged(before,change);
}

// As the same three for a theme.
void App::exportDesk() {
    auto path=selectFile(tool,L"Luardex デスク (*.luardex-desk)\0*.luardex-desk\0",true,deskExtension+1);
    if(path.empty()||exiting)return;
    if(!equal(fs::path(path).extension().wstring(),deskExtension)){
        path+=deskExtension;
        if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES&&MessageBoxW(tool,(filename(path)+
            L" は既にあります。置き換えますか？").c_str(),L"デスク",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)!=IDOK)return;
    }
    auto pack=exportDeskPack(cfg,{fs::path(path).stem().wstring(),{},{}});
    pack.look.light=lightTheme();
    if(!atomicWrite(path,serializeDeskPack(pack),false))
        MessageBoxW(tool,L"デスクを書き出せませんでした。",L"デスク",MB_OK|MB_ICONWARNING);
}

void App::importDesk(SettingsChange& change) {
    const auto path=selectFile(tool,L"Luardex デスク (*.luardex-desk)\0*.luardex-desk\0");
    if(path.empty())return;
    const auto refuse=[&](const wchar_t* why){MessageBoxW(tool,why,L"デスク",MB_OK|MB_ICONWARNING);};
    std::string bytes;
    if(!readPackFile(path,bytes)){refuse(L"デスクのファイルを読み込めませんでした。");return;}
    ThemePackError why{};
    const auto pack=parseDeskPack(bytes,&why);
    if(!pack){
        refuse(why==ThemePackError::tooLarge?L"ファイルが大きすぎます。デスクは 64 KiB までです。":
            why==ThemePackError::version?L"Luardex のデスクではないか、この版では読めない形式です。":
            why==ThemePackError::text?L"名前や説明に、表示できない文字か長すぎる文字列があります。このデスクは読み込みません。":
            L"デスクのファイルが壊れているか、形式が正しくありません。");
        return;
    }
    const auto question=describeDeskPack(*pack,cfg)+L"\nこのデスクを適用しますか？ 適用したあとは「元に戻す」で戻せます。";
    if(MessageBoxW(tool,question.c_str(),L"デスクを読み込む",MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDOK||exiting)return;
    lowerWidgets();
    const auto before=cfg;
    deskUndo=applyDeskPack(cfg,*pack);
    themeUndo.reset();
    themeChanged(before,change);
}

void App::undoDesk(SettingsChange& change) {
    if(!deskUndo)return;
    lowerWidgets();
    const auto before=cfg;
    revertDeskPack(cfg,*deskUndo);
    deskUndo.reset();
    themeChanged(before,change);
}

void App::undoTheme(SettingsChange& change) {
    if(!themeUndo)return;
    const auto before=cfg;
    revertThemePack(cfg,*themeUndo);
    themeUndo.reset();
    themeChanged(before,change);
}

// What the running app does after a pack, or taking one back, has changed the look. finishSettingsChange() follows.
void App::themeChanged(const Config& before,SettingsChange& change) {
    change.effects=configEffects(before,cfg); // The scale and the face are laid out by display().
    change.changed=true;
    if(!change.effects.display)beginToolFade(recolorFade); // display() makes the window again.
    if(cfg.wallAccent&&!safe)refreshWallpaperTint();
    material();
    // As after the sliders for the corner and the spacing: the backings follow the new shapes.
    measureBar();layoutBar();syncSurface(bar);layoutDropdown();syncSurface(dropdown);layoutDock();
    layoutDockIndicator();
}

void App::selectSettingChoice(int optionIndex) {
    auto& popup=settingsChoicePopup;
    if(!popup.anchor||optionIndex<0||static_cast<size_t>(optionIndex)>=popup.options.size())return;
    const int id=GetDlgCtrlID(popup.anchor)-setting;
    if(id==appearanceFontChoice&&popup.options[optionIndex].value==loadFontsOption){
        // Enumerated now and dropped with the list, so nothing stays resident.
        auto faces=ui::installedFaces(fontChoices);
        if(faces.empty()){
            log(L"Could not list installed fonts; offering the recommended faces");
            faces=recommendedFaces();
        }
        const std::wstring_view face=cfg.face.empty()?std::wstring_view(fontChoices.front()):cfg.face;
        int selected{};
        auto options=fontOptions(face,std::move(faces),false,selected);
        // Reopened rather than refilled, so the longer list is placed again from the field.
        closeSettingChoices();
        openSettingChoices(id,std::move(options),selected);
        return;
    }
    const bool changed=optionIndex!=popup.selected;
    auto value=std::move(popup.options[optionIndex]);
    const auto field=popup.anchor;
    closeSettingChoices(true);
    if(!changed)return;
    if(id>=pluginValue&&pluginPage.editDefinition&&id-pluginValue<static_cast<int>(pluginPage.editDefinition->fields.size())){
        // One of a plugin's own settings. It is read from here and saved with the others of the plugin.
        storeControlText(field,value.label.c_str());
        return;
    }
    if(id>=ownSceneSetting&&id<ownSceneSetting+static_cast<int>(ownSceneMost)*ownSceneStride){
        const auto at=static_cast<size_t>((id-ownSceneSetting)/ownSceneStride);
        if(at>=cfg.ownScenes.size())return;
        cfg.ownScenes[at].at=value.value;
        SettingsChange change;
        change.changed=true;
        finishSettingsChange(id,change);
        return;
    }
    switch(id){
    case layoutFirstSetting:cfg.layoutMode=value.value;break;
    case languageChoiceSetting:
        cfg.englishInterface=value.value==1;
        SetWindowTextW(tool,uiText(L"Luardex 設定").c_str());
        if(const auto close=GetDlgItem(tool,setting+98))SetWindowTextW(close,uiText(L"閉じる").c_str());
        SetWindowTextW(bar,uiText(L"Luardex トップバー").c_str());
        SetWindowTextW(dropdown,uiText(L"Luardex 詳細").c_str());
        remakeStore();
        break;
    case appearanceScaleChoice:cfg.uiScale=value.value;break;
    case shellDisplaySetting:cfg.shellDisplay=std::move(value.data);break;
    case launcherDensitySetting:cfg.launcherDensity=value.value;break;
    case launcherOrderSetting:cfg.launcherOrder=value.value;break;
    case launcherPositionSetting:cfg.launcherPosition=value.value;break;
    case launcherStyleSetting:cfg.launcherStyle=std::clamp(value.value,0,1);break;
    case appearanceAccentChoice:cfg.tint=value.value;material();break; // For the plugins and the pictures of the launcher.
    case appearanceFontChoice:cfg.face=std::move(value.label);break;
    case updateChannelChoice:selectUpdateChannel(value.value);return; // Not part of settings.json.
    default:return;
    }
    SettingsChange change;
    change.changed=true;
    finishSettingsChange(id,change);
}

bool App::handleBarSettings(int id,SettingsChange& change) {
    switch(id){
    case shellDisplaySetting:{
        const auto screens=shellDisplays();
        std::vector<SettingOption> options;
        int selected=-1;
        for(const auto& [path,name]:screens){
            if(path==cfg.shellDisplay)selected=static_cast<int>(options.size());
            options.push_back({name,0,path});
        }
        openSettingChoices(id,std::move(options),selected);
        return true;
    }
    case autoTopologySetting:cfg.autoTopologyRestore=!cfg.autoTopologyRestore;change.changed=true;break;
    case 11:cfg.reserveTop=!cfg.reserveTop;reserve();change.changed=true;break;
    case 12:case 13:case 14:{
        if(!toolList)return true;
        const int at=static_cast<int>(SendMessageW(toolList,LB_GETCURSEL,0,0));
        const int count=static_cast<int>(cfg.modules.size());
        if(at<0||at>=count)return true;
        const int top=static_cast<int>(SendMessageW(toolList,LB_GETTOPINDEX,0,0));
        const int module=cfg.modules[at];
        int selected=at;
        if(id==14){
            if(module==5||module==7)return true;
            if(SendMessageW(toolList,LB_DELETESTRING,at,0)==LB_ERR){
                log(L"Could not remove the row from the module list");
                return true;
            }
            cfg.modules.erase(cfg.modules.begin()+at);
            selected=std::min(at,count-2);
        }else{
            selected=at+(id==12?-1:1);
            if(selected<0||selected>=count)return true;
            // Insert before deleting so a failed allocation leaves the order intact.
            const int insert=selected+(selected>at);
            if(SendMessageW(toolList,LB_INSERTSTRING,insert,reinterpret_cast<LPARAM>(modules[module-1]))<0){
                log(L"Could not insert the row into the module list");
                return true;
            }
            if(SendMessageW(toolList,LB_DELETESTRING,at+(insert<=at),0)==LB_ERR){
                log(L"Could not move the row in the module list");
                buildTool();
                return true;
            }
            std::swap(cfg.modules[at],cfg.modules[selected]);
        }
        // Select after restoring the viewport so a move across its edge scrolls only as needed.
        if(selected>=0)SendMessageW(toolList,LB_SETTOPINDEX,std::min(top,static_cast<int>(cfg.modules.size())-1),0);
        SendMessageW(toolList,LB_SETCURSEL,selected,0);
        change.changed=true;
        change.rebuild=false;
        break;
    }
    case 15:{
        const auto orderList=toolList;
        if(!orderList)return true;
        SurfaceMenu menu(palette().card);
        if(!menu){log(L"Could not create the module menu");return true;}
        for(int i=1;i<=9;++i)
            if(i!=retiredWallpaperModule&&std::find(cfg.modules.begin(),cfg.modules.end(),i)==cfg.modules.end())
                menu.add(static_cast<UINT>(i),modules[i-1]);
        POINT cursor{};GetCursorPos(&cursor);
        int choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY,cursor.x,cursor.y,0,tool,nullptr);
        if(choice&&toolList==orderList){
            const auto row=SendMessageW(orderList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(modules[choice-1]));
            if(row<0){log(L"Could not add the row to the module list");return true;}
            cfg.modules.push_back(choice);
            SendMessageW(orderList,LB_SETCURSEL,row,0);
            change.changed=true;
            change.rebuild=false;
        }
        break;
    }
    case 22:cfg.showMedia=!cfg.showMedia;change.changed=true;break;
    case 25:cfg.showMetrics=!cfg.showMetrics;change.changed=true;break;
    case 63:cfg.showAdditionalClocks=!cfg.showAdditionalClocks;change.changed=true;break;
    case 64:cfg.showTrayApps=!cfg.showTrayApps;syncTrayApps();change.changed=true;break;
    default:return false;
    }
    return true;
}

bool App::handleDockSettings(int id,SettingsChange& change) {
    switch(id){
    case 16:case 17:
        cfg.dockAlways=id==17;change.changed=true;
        change.rebuild=updateSettingsSelection({{16,!cfg.dockAlways},{17,cfg.dockAlways}});
        break;
    case 65:cfg.dockWorkArea=!cfg.dockWorkArea;applyDockSpace();change.changed=true;break;
    default:return false;
    }
    return true;
}

bool App::handleWallpaperSettings(int id,SettingsChange& change) {
    switch(id){
    case 18:addWallpaper(tool);return true;
    case 19:stopVideo();change.changed=true;break;
    case 20:cfg.saver=!cfg.saver;change.changed=true;break;
    case 21:cfg.game=filename(windowText(gameEdit));cfg.keepPlaying=filename(windowText(ruleEdit));change.changed=true;break;
    case 53:case 54:galleryPage+=id==53?-1:1;galleryChoice=-1;buildTool();return true;
    case 55:{
        auto at=galleryChoice;
        if(at<0||static_cast<size_t>(at)>=galleryDisplayed.size())return true;
        if(!switchFavorite(cfg.favorites,galleryDisplayed[at])){
            MessageBoxW(tool,(favoritesFull()+L"。").c_str(),L"お気に入り",MB_OK|MB_ICONINFORMATION);
            return true;
        }
        change.changed=true;break;
    }
    case 56:
        if(galleryChoice>=0&&static_cast<size_t>(galleryChoice)<galleryDisplayed.size())
            applyWallpaper(std::wstring(galleryDisplayed[galleryChoice]),tool);
        return true;
    default:return false;
    }
    return true;
}

bool App::handleWidgetsSettings(int id,SettingsChange& change) {
    if(id>=widgetLookFirst&&id<widgetLookFirst+widgetLookCount*widgetLookStride){
        const int widget=(id-widgetLookFirst)/widgetLookStride,what=(id-widgetLookFirst)%widgetLookStride;
        auto& look=cfg.widget(static_cast<BuiltInWidget>(widget));
        if(what>=widgetLookCorner&&what<widgetLookCorner+4){
            look.stand(what-widgetLookCorner);
            const int first=id-look.corner;
            change.rebuild=updateSettingsSelection({{first,id==first},{first+1,id==first+1},
                {first+2,id==first+2},{first+3,id==first+3}});
        }
        else if(what>=widgetLookSize&&what<widgetLookSize+static_cast<int>(widgetSizeCount)){
            look.resize(static_cast<WidgetSize>(what-widgetLookSize));
            const int first=id-(what-widgetLookSize);
            change.rebuild=updateSettingsSelection({{first,id==first},{first+1,id==first+1},
                {first+2,id==first+2},{first+3,id==first+3}});
        }
        else if(what>=widgetLookStyle&&what<widgetLookStyle+3){
            look.dress(static_cast<WidgetLook>(what-widgetLookStyle));
            const int first=id-(what-widgetLookStyle);
            change.rebuild=updateSettingsSelection({{first,id==first},{first+1,id==first+1},{first+2,id==first+2}});
        }
        else if(what==widgetLookFainter||what==widgetLookStronger)
            look.opacity=std::clamp(look.opacity+(what==widgetLookFainter?-10:10),35,100);
        else return false;
        change.changed=true;
        return true;
    }
    switch(id){
    case widgetSaverSetting:cfg.widgetSaver=!cfg.widgetSaver;change.changed=true;break;
    case widgetPauseSetting:cfg.widgetPause=!cfg.widgetPause;change.changed=true;break;
    case widgetKeySetting:
        cfg.widgetKey=!cfg.widgetKey;
        syncWidgetKey(); // Before the page says whether it could be had.
        change.changed=true;
        break;
    case 32:showWidgets(cfg.widgets,BuiltInWidget::clock,!cfg.shows(BuiltInWidget::clock));change.changed=true;break;
    case 33:showWidgets(cfg.widgets,BuiltInWidget::stats,!cfg.shows(BuiltInWidget::stats));change.changed=true;break;
    case 34:showWidgets(cfg.widgets,BuiltInWidget::weather,!cfg.shows(BuiltInWidget::weather));change.changed=true;break;
    case 35:showWidgets(cfg.widgets,BuiltInWidget::media,!cfg.shows(BuiltInWidget::media));change.changed=true;break;
    case 36:{auto& m=cfg.widget(BuiltInWidget::media);m.mediaLeftAlign=!m.mediaLeftAlign;change.changed=true;break;}
    case 37:{auto& m=cfg.widget(BuiltInWidget::media);m.mediaShowAlbum=!m.mediaShowAlbum;change.changed=true;break;}
    case 38:case 39:{
        auto& m=cfg.widget(BuiltInWidget::media);
        m.mediaCover=(id==39);
        change.rebuild=updateSettingsSelection({{38,!m.mediaCover},{39,m.mediaCover}});
        change.changed=true;
        break;
    }
    case 40:case 41:cfg.widgetOpacity=std::clamp(cfg.widgetOpacity+(id==40?-10:10),35,100);change.changed=true;break; // Plugins'.
    default:return false;
    }
    return true;
}

bool App::handleNotificationsSettings(int id,SettingsChange& change) {
    if(id>=quietNoticeFirst&&id<quietNoticeFirst+static_cast<int>(quietNoticeLimit)){
        const auto at=static_cast<size_t>(id-quietNoticeFirst);
        if(at<cfg.quietNotices.size()){cfg.quietNotices.erase(cfg.quietNotices.begin()+static_cast<std::ptrdiff_t>(at));change.changed=true;}
        return true;
    }
    switch(id){
    case 23:
        cfg.notificationAccess=!cfg.notificationAccess;
        if(services) {
            if(cfg.notificationAccess)services->requestNotifications();
            else services->stopNotifications();
        }
        change.changed=true;break;
    case 24:launchTarget(L"ms-settings:notifications");return true;
    case welcomeSetting:cfg.welcomeBack=!cfg.welcomeBack;change.changed=true;break;
    case noticeTextSetting:cfg.hideNoticeText=!cfg.hideNoticeText;change.changed=true;break;
    case 31:cfg.showNotifications=!cfg.showNotifications;change.changed=true;break;
    case 46:
        if(cfg.persistNotices&&MessageBoxW(tool,L"保存した通知履歴を削除しますか？",L"永続履歴",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return true;
        cfg.persistNotices=!cfg.persistNotices;
        if(services)services->persistHistory(cfg.persistNotices);
        change.changed=true;break;
    default:return false;
    }
    return true;
}

bool App::handleWeatherSettings(int id,SettingsChange& change) {
    switch(id){
    case 42:
        cfg.city=windowText(cityEdit).substr(0,80);
        if(!cfg.city.empty()&&!cfg.weatherBar&&!cfg.shows(BuiltInWidget::weather))cfg.weatherBar=true;
        if(weather)weather->update(cfg.city,true);
        change.changed=true;break;
    case 43:cfg.weatherBar=!cfg.weatherBar;change.changed=true;break;
    case 44:launchTarget(L"https://open-meteo.com/");return true;
    case 45:launchTarget(L"https://open-meteo.com/en/licence");return true;
    default:return false;
    }
    return true;
}

bool App::handleRecoverySettings(int id,SettingsChange& change) {
    switch(id){
    case 26:taskbar(false,true);return true;
    case 27:taskbar(true);return true;
    case 28:cfg.hideTaskbar=!cfg.hideTaskbar;change.changed=true;taskbar(cfg.hideTaskbar);break;
    case 29:launchTarget(dataPath().wstring());return true;
    case 30:PostMessageW(bar,WM_CLOSE,0,0);return true;
    default:return false;
    }
    return true;
}

// A theme or material choice only recolors the page: move the selection instead of rebuilding it.
bool App::updateSettingsSelection(std::initializer_list<std::pair<int,bool>> choices) {
    for(const auto& [choice,on]:choices){
        const auto control=settingsBody.window?GetDlgItem(settingsBody.window,setting+choice):nullptr;
        if(!control)return true;
        if(on)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        else RemovePropW(control,L"DesktopExtension.SettingSelected");
        if(on)selectSegment(control);
    }
    return false;
}

void App::invalidateSegments(HWND row) {
    // In the pane of the row: that of the settings or of the store.
    for(auto child=GetWindow(GetParent(row),GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
        if(GetPropW(child,segmentRow)==row)InvalidateRect(child,nullptr,FALSE);
}

void App::selectSegment(HWND control) {
    const auto row=static_cast<HWND>(GetPropW(control,segmentRow));
    if(!row)return;
    const int to=(static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(control,segmentPlace)))&0xff)-1;
    const int was=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(row,segmentChosen)))-1;
    if(to==was)return;
    SetPropW(row,segmentChosen,reinterpret_cast<HANDLE>(static_cast<INT_PTR>(to+1)));
    // A slide under way turns from where it is.
    const double from=segmentSlide.start&&segmentSlide.row==row?
        ui::segmentPosition(segmentSlide.from,segmentSlide.to,motionSince(segmentSlide.start)):was;
    const auto left=segmentSlide.row;
    segmentSlide={row,from,to,0};
    // A selection still sliding in another row is left where it was drawn.
    if(left&&left!=row&&IsWindow(left))invalidateSegments(left);
    if(was>=0&&animationsEnabled()&&SetTimer(bar,segmentTimer,std::max(8u,1000u/std::max(60u,displayHz)),nullptr))
        segmentSlide.start=ticks();
    invalidateSegments(row);
}

void App::animateSegments() {
    if(!segmentSlide.start||!IsWindow(segmentSlide.row)){
        KillTimer(bar,segmentTimer);segmentSlide={};return;
    }
    const auto row=segmentSlide.row;
    if(motionSince(segmentSlide.start)>=ui::segmentSlideMs){KillTimer(bar,segmentTimer);segmentSlide={};}
    invalidateSegments(row);
}

void App::finishSettingsChange(int id,const SettingsChange& change) {
    if(id==63||change.effects.clocks)updateCalendarClocks();
    if(change.effects.plugins)syncPlugins(); // Before the page is rebuilt below.
    settingsChanged();
    measureBar();refreshWindows();policy();updateWidgets();syncDeskWidgets();
    if(weather&&(cfg.weatherBar||cfg.shows(BuiltInWidget::weather)))weather->update(cfg.city);
    sendPluginWeather(); // Also when the weather was just turned off.
    // display() also rebuilds the tool window and reserves the work area.
    if(id==47||id==52||id==shellDisplaySetting||change.effects.display){display();layoutSettings();sendPluginDisplay();}
    else{
        if(change.effects.reserve)reserve();
        // The language and a file with settings also change the list of pages.
        if(change.rebuild)buildTool(id==languageChoiceSetting||id==4||id==5);
    }
    // After display() as well: an import can change the scale and the Dock work area at once.
    if(change.effects.dockSpace)applyDockSpace();
}


void App::galleryGrid() {
    if(!tool)return;
    auto ordered=cfg.gallery;
    const auto favorite=[&](const auto& path){return std::find(cfg.favorites.begin(),cfg.favorites.end(),path)!=cfg.favorites.end();};
    std::stable_sort(ordered.begin(),ordered.end(),[&](const auto& a,const auto& b){return favorite(a)>favorite(b);});
    // The selection belongs to a picture, not to a place in the grid: favorites and applying reorder the list.
    if(galleryChoice>=0&&static_cast<size_t>(galleryChoice)<galleryDisplayed.size()){
        const auto chosen=std::find(ordered.begin(),ordered.end(),galleryDisplayed[galleryChoice]);
        galleryChoice=-1;
        if(chosen!=ordered.end()){
            const auto at=static_cast<int>(chosen-ordered.begin());
            galleryPage=at/galleryPageSize;galleryChoice=at%galleryPageSize;
        }
    }
    galleryPage=std::clamp(galleryPage,0,std::max(0,(static_cast<int>(ordered.size())-1)/galleryPageSize));
    const auto first=static_cast<size_t>(galleryPage)*galleryPageSize;
    const auto last=std::min(first+galleryPageSize,ordered.size());
    galleryDisplayed.assign(ordered.begin()+first,ordered.begin()+last);
    if(galleryChoice<0||static_cast<size_t>(galleryChoice)>=galleryDisplayed.size()){
        galleryChoice=-1;
        for(size_t i=0;i<galleryDisplayed.size();++i){
            if(cfg.video==galleryDisplayed[i]||cfg.image==galleryDisplayed[i]){galleryChoice=static_cast<int>(i);break;}
        }
    }
    for(size_t i=0;i<galleryDisplayed.size();++i){
        const auto& path=galleryDisplayed[i];
        auto name=filename(path);
        if(favorite(path))name=L"★ "+name;
        auto card=button(settingsBody.window,name.c_str(),setting+100+static_cast<int>(i),0,0,1);
        galleryButtons.push_back(card);
        if(thumbs)thumbs->request(path);
    }
}

void App::refreshGalleryIcons() {
    for(auto card:galleryButtons)InvalidateRect(card,nullptr,FALSE);
}

void App::drawGalleryButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    const auto isHover=paint.hover;
    const auto focused=paint.focused;
    const auto at=static_cast<size_t>(id-setting-100);
    if(at>=galleryDisplayed.size())return;
    const auto& path=galleryDisplayed[at];
    const bool chosen=galleryChoice==static_cast<int>(at);
    // The whole window is the card, so that the pictures end where the other rows do.
    ui::card(dc,r,p(ui::cardRadius),chosen||isHover?c.hover:c.card,chosen||focused?c.focus:c.line);
    RECT picture{p(7),p(7),r.right-p(7),p(72)};
    const bool ready=thumbs&&thumbs->draw(dc,picture,path);
    if(!ready)ui::icon(dc,isVideo(path)?Glyph::play:Glyph::wallpaper,
        symbolAt((width(r)-p(22))/2,p(29),p(22)),c.accent);
    if(isVideo(path)){
        ui::card(dc,{r.right-p(29),p(50),r.right-p(8),p(70)},p(6),c.card);
        ui::icon(dc,Glyph::play,symbolAt(r.right-p(26),p(52),p(15)),c.accent);
    }
    surfaceText(dc,caption,{p(8),p(76),r.right-p(7),r.bottom-p(5)},smallFont,c.text);
}
} // namespace dx
