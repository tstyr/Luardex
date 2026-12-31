// The pills of the top bar for what goes on now: a running task, the microphone in use and the privacy shield.
// Each takes room only while it has something to tell, and none of them has a timer.
#include "app/app.h"
#include "core/background.h"

namespace dx {
namespace {
constexpr int markSpan=32;
constexpr size_t namedApps=3; // In the tooltip of the microphone.
constexpr ULONGLONG captureLookGap=2000; // Windows can come and go far more often than recordings begin.
}

void App::createLiveButtons() {
    liveButtons[activityPill].button=child(bar,L"STATIC",L"",liveButtonBase+activityPill,0,0,0,0,SS_OWNERDRAW,false);
    for(const int slot:{micPill,shieldPill}){
        const auto handle=button(bar,L"",liveButtonBase+slot,0,0,0);
        liveButtons[slot].button=handle;
        if(!handle)continue;
        ShowWindow(handle,SW_HIDE);
        SetPropW(handle,ui::surfaceHoverControl,reinterpret_cast<HANDLE>(1));
    }
}

// Sets the sizes and returns their sum. With little room the task goes first and the microphone last.
int App::measureLiveButtons(int room) {
    int total=0;
    const auto take=[&](int slot,bool shown,int span){
        auto& item=liveButtons[slot];
        item.size=item.button&&shown&&total+p(span)<=room?p(span):0;
        total+=item.size;
    };
    take(micPill,micShown(*micNow),markSpan);
    take(shieldPill,privacy.shown(),markSpan);
    const bool busy=activityShown(activity);
    take(activityPill,busy,busy?activitySpan(MulDiv(ui::textWidth(activityWidestText(activity),smallFont),96,std::max(1,p(96)))):0);
    return total;
}

int App::placeLiveButtons(int total) {
    for(auto& item:liveButtons){
        item.pos=total-p(barSpacing());
        total+=item.size;
    }
    return total;
}

bool App::isLiveButton(HWND control) const {
    return control&&std::any_of(liveButtons.begin(),liveButtons.end(),[&](const BarItem& item){return item.button==control;});
}

// The two lines of the tooltip: what is, and what a press does.
std::array<std::wstring,2> App::liveTip(int slot) const {
    if(slot==micPill){
        const bool muted=micMuted(*micNow);
        const auto& apps=micNow->activeApps;
        auto text=uiText(muted?L"マイクはミュート中":L"マイクを使用中");
        for(size_t i=0;i<std::min(apps.size(),namedApps);++i)
            text+=(i?L", ":L": ")+(apps[i].name.empty()?uiText(L"アプリ"):apps[i].name);
        if(apps.size()>namedApps)text+=L" +"+std::to_wstring(apps.size()-namedApps);
        return {text,uiText(muted?L"クリックでミュートを解除":L"クリックでミュート")};
    }
    if(slot==shieldPill){
        const auto state=!privacy.active()?L"オフ（手動）":privacy.mode==ShieldMode::automatic?L"オン（自動）":L"オン（手動）";
        return {uiText(L"プライバシーシールド")+L": "+uiText(state),
            uiText(privacy.active()?L"クリックで通知の本文を表示":L"クリックで通知の本文を隠す")};
    }
    return {activityText(activity),{}};
}

// The texts of the controls are what a screen reader says of them.
void App::refreshLiveButton(int slot,bool measure) {
    const auto handle=liveButtons[slot].button;
    if(!handle)return;
    const auto tip=liveTip(slot);
    const auto name=tip[1].empty()?tip[0]:tip[0]+L"、"+tip[1];
    if(windowText(handle)!=name)SetWindowTextW(handle,name.c_str());
    if(measure)measureBar();
    if(trayHoverTarget==handle){
        if(!liveButtons[slot].size)hoverTray(nullptr);
        else if(trayTip.window&&IsWindowVisible(trayTip.window))showTrayTip();
    }
    InvalidateRect(handle,nullptr,FALSE);
}

// Shows a task on the bar until it is called with an empty one. The caller reports progress as it is made;
// nothing here asks for it.
void App::setActivity(ActivityPill next) {
    const auto change=activityChange(activity,next);
    activity=std::move(next);
    if(change!=ActivityChange::none)refreshLiveButton(activityPill,change==ActivityChange::layout);
}

void App::micChanged() {
    auto next=mic.snapshot();
    const auto change=micChange(*micNow,*next);
    micNow=std::move(next);
    if(!change)return;
    refreshLiveButton(micPill,change.visibility);
    if(change.apps&&!captureUnknown)showPrivacyShield(withCapture(captureRunning)); // Some programs count only during a call.
}

// Called when the windows have changed, and regularly only while there is something to hide or the end of a
// recording to notice. captureLooked() gets the answer.
void App::updatePrivacyShield() {
    // Switched on by hand, it hides everything whatever runs.
    KillTimer(bar,captureTimer);
    if(safe||privacy.mode==ShieldMode::forceOn)return;
    const auto now=ticks();
    const bool soon=captureLookAt&&now-captureLookAt<captureLookGap;
    bool begun=false;
    if(!soon){
        std::lock_guard lock(captureLook->lock);
        if(!captureLook->busy){
            captureLook->busy=true;captureLook->owner=bar;captureLook->number=captureNumber;
            begun=true;
        }
    }
    if(!begun){
        SetTimer(bar,captureTimer,static_cast<UINT>(captureLookGap),nullptr); // The last change counts as well.
        return;
    }
    captureLookAt=now;
    if(runInBackground(L"privacy shield",[look=captureLook]{
        std::optional<std::vector<std::wstring>> running;
        try{running=runningCaptureApps(defaultCaptureApps());}catch(...){} // Out of memory: as if Windows gave no list.
        std::lock_guard lock(look->lock);
        look->running=std::move(running);look->busy=false;
        if(look->owner)PostMessageW(look->owner,captureReady,0,0);
    }))return;
    {std::lock_guard lock(captureLook->lock);captureLook->busy=false;}
    showPrivacyShield(withCapture(std::nullopt));
}

void App::captureLooked() {
    std::optional<std::vector<std::wstring>> running;
    {
        std::lock_guard lock(captureLook->lock);
        if(captureLook->number!=captureNumber)return;
        running=captureLook->running;
    }
    showPrivacyShield(withCapture(running));
}

// At once, where the answer decides what is shown next.
PrivacyShield App::lookForCapture() {
    ++captureNumber;
    return withCapture(runningCaptureApps(defaultCaptureApps()));
}

PrivacyShield App::withCapture(const std::optional<std::vector<std::wstring>>& running) {
    auto next=privacy;
    if(running){
        std::vector<std::wstring> onMic;
        for(const auto& app:micNow->activeApps)onMic.push_back(app.exe);
        next.found(captureDetected(*running,onMic,defaultCaptureApps()));
        captureRunning=*running;
        captureUnknown=false;
    }else if(!std::exchange(captureUnknown,true))log(L"Privacy shield: the running programs could not be read"); // It stays as it was.
    return next;
}

void App::togglePrivacyShield() {
    // The opposite of what was on screen when it was pressed, also if a program has started or ended since.
    const bool wanted=!privacy.active();
    auto next=lookForCapture();
    next.set(wanted);
    showPrivacyShield(next);
}

void App::showPrivacyShield(const PrivacyShield& next) {
    if(next==privacy)return;
    const bool hidden=privacy.active(),shown=privacy.shown();
    privacy=next;
    refreshLiveButton(shieldPill,shown!=privacy.shown());
    if(hidden==privacy.active())return;
    if(noticePane.window){
        // The cards have the text in their names too. A pressed one is left alone until it is released.
        if(GetCapture())refreshNoticePanel=true;
        else layoutNotices();
        InvalidateRect(noticePane.window,nullptr,FALSE);
    }else if(panel==Panel::fresh)InvalidateRect(dropdown,nullptr,FALSE);
}

// hide: the setting that applies where the text is shown.
std::wstring App::noticeBody(const Notice& notice,bool hide) const {
    if(notice.body.empty()||!effectiveHideNoticeText(hide,privacy.active()))return noticeText(notice.body);
    return privacy.active()||layoutProfile(activeLayout).privacyShield?uiText(L"プライバシーシールドで本文を隠しています"):L"本文は表示しない設定です";
}

void App::pressLive(int slot) {
    hoverTray(nullptr);
    if(slot==shieldPill)togglePrivacyShield();
    if(slot==micPill)for(const auto& key:micToggleKeys(*micNow))mic.toggleMute(key);
}

void App::drawLiveButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    const auto dc=paint.dc;
    const int slot=paint.id-liveButtonBase;
    if(slot==activityPill){
        const auto percent=activityPercent(activity);
        const int line=p(3),middle=height(r)/2;
        ui::label(dc,activityText(activity),{p(6),0,r.right-p(6),percent?r.bottom-p(6):r.bottom},smallFont,c.text,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        if(percent)ui::progress(dc,{p(8),middle+p(9),r.right-p(8),middle+p(9)+line},*percent,c,false);
        return;
    }
    auto box=paint.cardBox;
    box.top+=p(3);box.bottom-=p(3);
    const bool shield=slot==shieldPill,on=shield&&privacy.active();
    if(on||paint.pressed||paint.focused)
        ui::card(dc,box,p(ui::groupRadius),paint.pressed?c.hover:on?c.raised:CLR_INVALID,paint.focused?c.focus:CLR_INVALID);
    if(shield){
        paint.centered(Glyph::shield,p(16),on?c.accent:c.quiet);
        return;
    }
    // Filled while it hears, a ring while it is muted: the two differ without their colour.
    const auto amber=contrast?c.text:lightTheme()?RGB(190,88,0):RGB(255,170,60);
    const int size=p(10);
    auto dot=symbolAt((width(r)-size)/2,(height(r)-size)/2,size);
    if(!micMuted(*micNow)){ui::card(dc,dot,size/2,amber);return;}
    ui::card(dc,dot,size/2,CLR_INVALID,amber);
    InflateRect(&dot,-1,-1);
    ui::card(dc,dot,size/2-1,CLR_INVALID,amber);
}
} // namespace dx
