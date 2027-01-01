// The setup at the first start: the window of the settings without its list of pages, one question after another. And
// the start after the sign-in, which the page "General" shows as well.
#include "app/app.h"
#include "app/tool/settings_page_builder.h"
#include "update/layout.h"

namespace dx {
namespace {
struct SetupStep { const wchar_t *title,*description; Glyph glyph; };
// The folder of the installation that this program belongs to; none where it was only unpacked.
std::pair<fs::path,std::optional<fs::path>> ownProgram() {
    std::wstring path(32768,L'\0');
    path.resize(GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size())));
    return {path,update::installRootOf(path)};
}
constexpr std::array<SetupStep,setupSteps> steps{{
    {L"Luardex へようこそ",L"いくつかの質問に答えて始めます。あとから設定でいつでも変えられます。",Glyph::settings},
    {L"見た目を選ぶ",L"選ぶとすぐに変わります。",Glyph::palette},
    {L"標準タスクバー",L"Windows のタスクバーを残すか、隠すかを選びます。",Glyph::dock},
    {L"サインインしたとき",L"Luardex を自動で始めるかを選びます。",Glyph::power},
}};
}

const wchar_t* App::setupTitle() const { return steps[static_cast<size_t>(setupStep)].title; }
const wchar_t* App::setupDescription() const { return steps[static_cast<size_t>(setupStep)].description; }
Glyph App::setupGlyph() const { return steps[static_cast<size_t>(setupStep)].glyph; }
std::wstring App::setupPlace() const { return std::to_wstring(setupStep+1)+L" / "+std::to_wstring(setupSteps); }

// Asked for again, it goes on where it is.
void App::showSetup() {
    if(safe||exiting)return;
    if(setupStep<0){
        page=0;
        setupHidesTaskbar=!firstRunSetup&&cfg.hideTaskbar;
    }
    setupAsked=true;
    showTool(Tool::settings);
    setupAsked=false; // Also when a question of a plugin kept the window as it was.
}

// The buttons below the page, which stay while the steps change.
void App::buildSetupButtons() {
    setupBackButton=button(tool,uiText(L"戻る").c_str(),setting+setupBackSetting,0,0,1,1);
    setupNextButton=button(tool,L"",setting+setupNextSetting,0,0,1,1);
    for(const auto control:{setupBackButton,setupNextButton})if(control){
        SetPropW(control,L"DesktopExtension.SettingCommand",reinterpret_cast<HANDLE>(1));
        toolChildren.push_back(control);
    }
    if(setupNextButton)SetPropW(setupNextButton,settingPrimary,reinterpret_cast<HANDLE>(1));
    updateSetupButtons();
}

void App::updateSetupButtons() {
    if(!setupNextButton||!setupBackButton)return;
    const bool first=setupStep==0;
    if(first&&GetFocus()==setupBackButton)SetFocus(setupNextButton);
    ShowWindow(setupBackButton,first?SW_HIDE:SW_SHOWNA);
    SetWindowTextW(setupNextButton,uiText(setupStep+1==setupSteps?L"始める":L"次へ").c_str());
    // Which step it is, for a screen reader: it reads the name of the pane when the focus goes there.
    SetWindowTextW(settingsBody.window,(uiText(setupTitle())+L" "+setupPlace()).c_str());
}

void App::turnSetup(int by) {
    const int to=setupStep+by;
    if(setupStep<0||to<0)return;
    if(to<setupSteps){
        setupStep=to;
        updateSetupButtons();
        buildTool();
        return;
    }
    // Only here: one who leaves before keeps the taskbar as it is.
    firstRunSetup=false;
    const bool hide=setupHidesTaskbar&&!noTaskbar;
    if(!noTaskbar&&cfg.hideTaskbar!=hide){
        cfg.hideTaskbar=hide;
        taskbar(hide);
    }
    SettingsChange change;
    change.rebuild=false;
    finishSettingsChange(setupNextSetting,change);
    closeTool();
}

bool App::handleSetupSettings(int id) {
    switch(id){
    case setupOpenSetting:showSetup();return true;
    case setupBackSetting:turnSetup(-1);return true;
    case setupNextSetting:turnSetup(1);return true;
    case setupKeepSetting:case setupHideSetting:
        if(setupStep<0||noTaskbar)return true;
        setupHidesTaskbar=id==setupHideSetting;
        updateSettingsSelection({{setupKeepSetting,!setupHidesTaskbar},{setupHideSetting,setupHidesTaskbar}});
        return true;
    case startupSetting:{
        if(safe||exercise||!reviewAssets.empty())return true;
        const auto place=ownStartup();
        const auto now=readStartup(place);
        if(now==StartupEntry::stopped){ // Only the user undoes what they chose in Windows.
            launchTarget(L"ms-settings:startupapps");
            return true;
        }
        const int was=settingToggleState(id);
        if(!writeStartup(place,now!=StartupEntry::on)){
            log(L"Could not change the start after the sign-in");
            MessageBoxW(tool,uiText(L"サインイン時の起動を変更できませんでした。").c_str(),L"Luardex",MB_OK|MB_ICONWARNING);
        }
        rebuildSettingsPage();
        slideSettingToggle(id,was);
        return true;
    }
    default:return false;
    }
}

// An installation is started by the program beside its versions, which the entry of the installer names too.
StartupPlace App::ownStartup() const {
    const auto [path,root]=ownProgram();
    return startupPlace(root?*root/L"Luardex.exe":path,dataProfile()==DataProfile::development);
}

// The user comes back from the settings of Windows, where the entry may have been switched.
void App::startupMayHaveChanged() {
    if(!startupShown||!settingsOpen()||settingsBuilding||readStartup(ownStartup())==*startupShown)return;
    rebuildSettingsPage();
}

void App::SettingsPageBuilder::startup() {
    const auto state=readStartup(app.ownStartup());
    app.startupShown=state;
    constexpr const wchar_t* name=L"サインイン時に起動";
    switch(state){
    case StartupEntry::unavailable:text(name,L"この版では設定できません。");break;
    case StartupEntry::stopped:
        command(name,L"Windows の設定を開く",startupSetting);
        footnote(L"Windows の「スタートアップ アプリ」でオフになっています。自動で始めるには、そこでオンにします。");
        break;
    case StartupEntry::elsewhere:
        toggle(name,startupSetting,false,L"別の場所にある Luardex が登録されています。オンにすると、この Luardex に替えます。");
        break;
    default:toggle(name,startupSetting,state==StartupEntry::on);
    }
}

void App::SettingsPageBuilder::setup() {
    switch(app.setupStep){
    case 0:
        group(L"言語");
        choice(L"画面の言語",app.cfg.englishInterface?L"English":L"日本語",languageChoiceSetting);
        group(L"Luardex が加えるもの");
        text(L"トップバー",L"時計、通知、再生中の曲、進行中の作業を画面の上に表示します。");
        text(L"Dock",L"よく使うアプリと開いているアプリを画面の下に並べます。");
        text(L"ランチャー",L"アプリ、ファイル、設定を探して開きます。Ctrl + Alt + Space でいつでも開けます。");
        break;
    case 1:
        group(L"テーマ");
        segments(L"カラーモード",{selected(L"ライト",8,!app.cfg.systemTheme&&app.cfg.light),
            selected(L"ダーク",9,!app.cfg.systemTheme&&!app.cfg.light),selected(L"システム",57,app.cfg.systemTheme)});
        choice(L"アクセント",accentChoices[app.cfg.tint],appearanceAccentChoice);
        toggle(L"壁紙からアクセントを取得",58,app.cfg.wallAccent);
        group(L"マテリアル");
        add(Kind::cards,{selected(L"ガラス",6,app.cfg.glass),selected(L"ソフト半透明",7,!app.cfg.glass)},false);
        break;
    case 2:
        group(L"使い方");
        if(app.noTaskbar)text(L"標準タスクバーを残して使う",L"この起動では、標準タスクバーを隠せません。");
        else segments(L"標準タスクバー",{selected(L"残す",setupKeepSetting,!app.setupHidesTaskbar),
            selected(L"隠す",setupHideSetting,app.setupHidesTaskbar)});
        footnote(L"迷ったら「残す」を選んでください。隠しても Windows のタスクバーは消えず、Luardex を終了すると戻ります。"
            L"タスクバーは、最後の「始める」を押すまで変わりません。");
        group(L"いつでも戻せます");
        value(L"タスクバー復旧",L"Ctrl + Alt + Shift + F12");
        break;
    default:
        group(L"起動");
        startup();
        footnote(ownProgram().second?L"オンにするまで登録しません。アンインストールすると、登録も消えます。":
            L"オンにするまで登録しません。Luardex のフォルダーを移すか消すときは、先にオフにしてください。");
        group(L"覚えておくと便利なキー");
        value(L"アプリ検索",L"Ctrl + Alt + Space");
        if(app.cfg.widgetKey)value(L"ウィジェットを手前に出す",L"Ctrl + Alt + W");
        value(L"タスクバー復旧",L"Ctrl + Alt + Shift + F12");
    }
}
} // namespace dx
