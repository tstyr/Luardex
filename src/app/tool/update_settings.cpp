// The application's side of updates: it shows what LuardexUpdater.exe wrote, starts it when asked and
// answers its health check. Downloading, verifying and applying happen in that program, never here.
#include "app/app.h"
#include "app/tool/settings_choices.h"
#include "services/app_catalog.h"
#include "update/files.h"
#include "update/layout.h"
#include "update/shared.h"
#include "luardex_version.h"

namespace dx {
namespace fs = std::filesystem;
namespace {
constexpr wchar_t releasesPage[]=L"https://github.com/tstyr/Luardex/releases";
constexpr UINT updateStartDelay=20000, updateNoticeLife=60000, updateNoticeIcon=1;

fs::path modulePath(){
    std::wstring path(32768,L'\0');
    path.resize(GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size())));
    return path;
}
std::optional<update::Layout> installation(){
    const auto root=update::installRootOf(modulePath());
    if(!root)return std::nullopt;
    return update::Layout{*root};
}
std::wstring megabytes(unsigned long long bytes){
    wchar_t text[32]{};
    swprintf_s(text,L"%.1f",static_cast<double>(bytes)/(1024.0*1024.0));
    return text;
}
}

bool updaterRunning(){
    const HANDLE running=OpenMutexW(SYNCHRONIZE,FALSE,update::updaterMutex);
    if(running)CloseHandle(running);
    return running!=nullptr;
}

// The updater keeps a new version only when this arrives: started, the settings read, and the taskbar
// recoverable where this version hides it. Not while a restore of the taskbar is still unconfirmed, nor before
// the video wallpaper of the start was opened.
void App::reportHealth(){
    if(!update::healthToken(healthToken))return;
    if(settingsDamaged||trayRestore.pending||!firstVideo.empty()||(cfg.hideTaskbar&&!safe&&!noTaskbar&&!guard)){
        log(L"Update health withheld");
        return;
    }
    const HANDLE healthy=OpenEventW(EVENT_MODIFY_STATE,FALSE,update::healthEventName(healthToken).c_str());
    healthToken.clear(); // Asked once: from here on it is reported, or nobody waits for it any more.
    if(!healthy){log(L"Update health event unavailable");return;}
    if(!SetEvent(healthy))log(L"Update health not reported");
    CloseHandle(healthy);
}

bool App::updatesInstalled() const {
    return installation()&&update::fileExists(modulePath().parent_path()/L"LuardexUpdater.exe");
}

std::wstring App::installedPreviousVersion() const {
    const auto layout=installation();
    const auto state=layout?update::readInstallation(*layout):std::nullopt;
    return state?state->previous:std::wstring{};
}

bool App::startUpdater(const wchar_t* command){
    if(updateUi.updater)return false;
    updateUi.problem.clear();
    updateUi.checkQuiet=false;
    const auto program=modulePath().parent_path()/L"LuardexUpdater.exe";
    std::wstring line=L"\""+program.wstring()+L"\"";
    if(dataProfile()==DataProfile::development){line+=L' ';line+=developmentProfileOption;}
    line+=L' ';line+=command;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if(!CreateProcessW(program.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,program.parent_path().c_str(),
            &startup,&child)){
        log(L"Updater not started "+errorHex(HRESULT_FROM_WIN32(GetLastError())));
        updateUi.problem=L"更新プログラムを起動できません。インストーラーで修復してください。";
        return false;
    }
    CloseHandle(child.hThread);
    updateUi.updater=child.hProcess;
    if(!SetTimer(bar,updateTimer,300,nullptr))log(L"Updater progress unavailable");
    return true;
}

// Runs only while an updater is at work: reads its progress and notices its end.
void App::pollUpdater(){
    bool ended=false;
    if(updateUi.updater&&WaitForSingleObject(updateUi.updater,0)!=WAIT_TIMEOUT){
        DWORD code=1;
        if(!GetExitCodeProcess(updateUi.updater,&code))code=1;
        CloseHandle(updateUi.updater);updateUi.updater=nullptr;
        ended=true;
        // 4: another updater holds the mutex. Neither it nor a crash leaves a state that says so.
        if(code==4)updateUi.problem=L"別の更新処理が実行中です。終わってから再試行してください。";
        else if(code!=0&&update::loadStatus(dataPath()).state!=update::State::failed)
            updateUi.problem=L"更新の処理が完了しませんでした。再試行してください。";
        if(updateUi.checkQuiet){updateUi.checkQuiet=false;if(code==0)showUpdateNotice();}
    }
    const bool running=updateUi.updater||updaterRunning();
    if(!running)KillTimer(bar,updateTimer);
    if(!tool||toolType!=Tool::settings||page!=aboutPage||settingsChoicePopup.window||!settingsBody.window)return;
    const auto report=currentUpdateStatus();
    if(ended||report.state!=updateUi.pageState||running!=updateUi.pageRunning){buildTool();return;}
    if(const auto label=GetDlgItem(settingsBody.window,setting+updateProgressLabel)){
        const auto text=updateProgressText(report);
        if(windowText(label)!=text){
            SetWindowTextW(label,text.c_str());
            InvalidateRect(label,nullptr,FALSE);
        }
    }
}

update::Status App::currentUpdateStatus() const {
    auto report=update::loadStatus(dataPath());
    // A state left behind by an updater that ended is not what is happening.
    if(update::busyState(report.state)&&!updateUi.updater&&!updaterRunning()){
        report.state=update::State::failed;
        report.message=L"前回の更新の処理が途中で終わりました。再試行してください。";
    }
    return report;
}

std::wstring App::updateProgressText(const update::Status& report) const {
    using update::State;
    std::wstring text;
    switch(report.state){
    case State::idle:text=report.checkedAt?L"新しい版はありません。":L"まだ確認していません。";break;
    case State::checking:text=L"確認しています…";break;
    case State::available:text=L"新しい版があります。";break;
    case State::downloading:
        text=L"ダウンロードしています";
        if(report.total)text+=L" "+std::to_wstring(std::min(100ull,report.received*100/report.total))+L"%（"+
            megabytes(report.received)+L" / "+megabytes(report.total)+L" MB）";
        break;
    case State::verifying:text=L"内容を検証しています…";break;
    case State::staging:text=L"展開しています…";break;
    case State::ready:text=L"適用の準備ができました。";break;
    case State::applying:text=L"適用しています…";break;
    case State::healthChecking:text=L"新しい版の起動を確認しています…";break;
    case State::completed:text=L"更新が完了しました。";break;
    case State::failed:text=L"完了できませんでした。";break;
    case State::rollingBack:text=L"元の版に戻しています…";break;
    }
    if(!updateUi.problem.empty())text+=L"\n"+updateUi.problem;
    else if(!report.message.empty()&&report.state!=State::idle)text+=L"\n"+report.message;
    return text;
}

void App::updateCommand(int id,int wasToggle){
    auto preferences=update::loadPreferences(dataPath());
    bool toggled=false;
    switch(id){
    case updateCheckSetting:startUpdater(L"check");break;
    case updateDownloadSetting:startUpdater(L"download");break;
    // The updater closes this program, switches the version and starts it again.
    case updateApplySetting:startUpdater(L"apply");break;
    case updateRollbackSetting:startUpdater(L"rollback");break;
    case updateCancelSetting:
        if(const HANDLE cancel=OpenEventW(EVENT_MODIFY_STATE,FALSE,update::cancelEvent)){
            if(!SetEvent(cancel))log(L"Update cancel failed");
            CloseHandle(cancel);
        }
        return;
    case updatePageSetting:{
        // The address comes from a file: only this project's release pages are opened.
        const auto url=update::loadStatus(dataPath()).releaseUrl;
        launchTarget(url.starts_with(std::wstring(releasesPage)+L"/")?url:std::wstring(releasesPage));
        return;
    }
    case updateChannelChoice:{
        std::vector<SettingOption> options;
        for(const auto channel:{update::Channel::stable,update::Channel::preview,update::Channel::nightly})
            options.push_back({updateChannelName(static_cast<int>(channel)),static_cast<int>(channel)});
        openSettingChoices(id,std::move(options),static_cast<int>(preferences.channel));
        return;
    }
    case updateStartupSetting:preferences.checkAtStartup=!preferences.checkAtStartup;toggled=true;break;
    case updateAutoSetting:preferences.autoDownload=!preferences.autoDownload;toggled=true;break;
    case updateNotifySetting:preferences.notify=!preferences.notify;toggled=true;break;
    default:return;
    }
    if(toggled&&!update::savePreferences(dataPath(),preferences)){
        log(L"Update preferences not saved");
        updateUi.problem=L"更新の設定を保存できません。";
        buildTool();
        return;
    }
    if(!toggled){buildTool();return;}
    if(!updateSettingToggle(id,wasToggle)){buildTool();slideSettingToggle(id,wasToggle);}
}

const wchar_t* updateChannelName(int channel){
    return channel==static_cast<int>(update::Channel::stable)?L"安定版":
        channel==static_cast<int>(update::Channel::nightly)?L"ナイトリー":L"プレビュー";
}

void App::selectUpdateChannel(int channel){
    auto preferences=update::loadPreferences(dataPath());
    preferences.channel=static_cast<update::Channel>(channel);
    if(!update::savePreferences(dataPath(),preferences)){
        log(L"Update preferences not saved");
        updateUi.problem=L"更新の設定を保存できません。";
    }
    buildTool();
}

// Only an installed copy checks by itself, and never in safe mode or a test run.
void App::scheduleUpdateCheck(){
    if(safe||exercise||inspection||notificationProbe||!reviewAssets.empty()||!testVideo.empty()||
        !updatesInstalled()||!update::loadPreferences(dataPath()).checkAtStartup)return;
    if(!SetTimer(bar,updateStartTimer,updateStartDelay,nullptr))log(L"Update check not scheduled");
}

void App::checkForUpdatesQuietly(){
    // During an update the updater itself started this program; it is not interrupted.
    if(updateUi.updater||updaterRunning())return;
    if(startUpdater(L"check"))updateUi.checkQuiet=true;
}

// Once for each version: a Windows notification that opens the page. Nothing is downloaded or applied here.
void App::showUpdateNotice(){
    const auto report=update::loadStatus(dataPath());
    if(report.state!=update::State::available&&report.state!=update::State::ready)return;
    if(!update::loadPreferences(dataPath()).notify)return;
    const auto record=dataPath()/L"update-notified.state";
    const auto kept=update::readRecord(record);
    const auto seen=kept.values.find("version");
    if(seen!=kept.values.end()&&seen->second==report.latest)return;
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd=bar;icon.uID=updateNoticeIcon;
    icon.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP|NIF_INFO|NIF_SHOWTIP;
    icon.uCallbackMessage=updateNoticeMessage;
    icon.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(101));
    wcscpy_s(icon.szTip,L"Luardex の更新");
    wcscpy_s(icon.szInfoTitle,L"Luardex の更新があります");
    const auto text=report.latest+(report.state==update::State::ready?L" を適用できます。":L" が公開されています。")+
        L"クリックすると設定を開きます。";
    wcsncpy_s(icon.szInfo,text.c_str(),_TRUNCATE);
    icon.dwInfoFlags=NIIF_INFO|NIIF_RESPECT_QUIET_TIME;
    if(updateUi.noticeShown)removeUpdateNotice();
    if(!Shell_NotifyIconW(NIM_ADD,&icon)){log(L"Update notification unavailable");return;}
    updateUi.noticeShown=true;
    icon.uVersion=NOTIFYICON_VERSION_4;
    if(!Shell_NotifyIconW(NIM_SETVERSION,&icon))log(L"Update notification version unavailable");
    if(!SetTimer(bar,updateNoticeTimer,updateNoticeLife,nullptr))log(L"Update notification timer unavailable");
    if(!update::writeRecord(record,{{"version",report.latest}}))log(L"Update notification not recorded");
}

void App::updateNoticeEvent(UINT event){
    if(event==NIN_BALLOONUSERCLICK||event==NIN_SELECT||event==NIN_KEYSELECT){
        removeUpdateNotice();
        openRoute(routeNumber(L"settings-about"));
    }else if(event==NIN_BALLOONTIMEOUT)removeUpdateNotice();
}

void App::removeUpdateNotice(){
    KillTimer(bar,updateNoticeTimer);
    if(!updateUi.noticeShown)return;
    NOTIFYICONDATAW icon{sizeof(icon)};
    icon.hWnd=bar;icon.uID=updateNoticeIcon;
    if(!Shell_NotifyIconW(NIM_DELETE,&icon))log(L"Update notification not removed");
    updateUi.noticeShown=false;
}
}
