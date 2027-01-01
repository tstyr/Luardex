#include "app/app.h"

namespace dx {
// Whether Windows lets programs animate what they show. Remote Desktop turns that setting of Windows off for
// its session, whatever the user has chosen on the computer. The app then goes by a choice of its own
// (Config::remoteMotion), which is off until the user turns it on.
bool App::windowsMotion() const {
    if(cfg.remoteMotion&&GetSystemMetrics(SM_REMOTESESSION))return true;
    BOOL enabled=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    return enabled!=FALSE;
}

// Movements of whole pages stay away from a remote session, also one that lets programs animate.
bool App::remoteStill() const { return !cfg.remoteMotion&&GetSystemMetrics(SM_REMOTESESSION)!=0; }

bool App::animationsEnabled() const { return windowsMotion()&&!cfg.reduceMotion; }

RECT App::placeDropdown(int w,int h) const {
    RECT barBounds{},anchor{};
    if(!GetWindowRect(bar,&barBounds))return {};
    if(panel==Panel::plugin)anchor=pluginPanelAnchor();
    else if(panelModule){
        const auto& item=panelModule==trayModule?trayUi.buttons.back():barItems[panelModule-1];
        if(IsWindowVisible(item.button))GetWindowRect(item.button,&anchor);
        else if(item.size){
            const auto start=barBounds.left+item.pos+(width(barBounds)-motion.targetWidth())/2;
            anchor={start,barBounds.top,start+item.size,barBounds.bottom};
        }
    }
    if(IsRectEmpty(&anchor))anchor=barBounds;
    const auto left=screen.rcWork.left+p(10);
    const auto right=screen.rcWork.right-p(10);
    if(w<=0||h<=0||right-left<w)return {};
    const auto x=std::clamp<LONG>(anchor.left+(width(anchor)-w)/2,left,right-w);
    const int y=barBounds.bottom+p(7);
    return {x,y,x+w,y+h};
}

void App::alignDropdown() {
    if(!IsWindowVisible(dropdown)||IsRectEmpty(&dropdownVisual.bounds))return;
    const auto next=placeDropdown(width(dropdownVisual.bounds),height(dropdownVisual.bounds));
    if(IsRectEmpty(&next)||EqualRect(&next,&dropdownVisual.bounds))return;
    dropdownVisual.bounds=next;
    const int y=next.top+static_cast<int>(std::lround(dropdownVisual.pose.offset*p(96)/96.0));
    SetWindowPos(dropdown,nullptr,next.left,y,0,0,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSIZE|SWP_NOOWNERZORDER);
    const RECT shifted{next.left,y,next.left+width(next),y+height(next)};
    if(!dropdownGlass||!dropdownSurface.present(shifted,dropdownAlpha()))syncSurface(dropdown);
}

int App::dropdownRoom() const {
    RECT barBounds{};
    if(!GetWindowRect(bar,&barBounds))return 0;
    return static_cast<int>(screen.rcWork.bottom)-(barBounds.bottom+p(7))-p(8);
}

void App::layoutDropdown() {
    if(!dropdown||panel==Panel::closed)return;
    SIZE size{};
    switch(panel){
    case Panel::media:size={406,203};break;
    case Panel::notice:size=noticePane.window?noticePanelSize():SIZE{430,238};break;
    case Panel::control:
        size=controlOverview()?controlCenterSize():mixerPage()?mixerPanelSize():listPage()?listPanelSize():SIZE{430,340};
        break;
    case Panel::monitor:size={422,278};break;
    case Panel::calendar:{
        const int count=additionalClockCount();
        size={316,298+(count?12+count*25:0)};
        break;
    }
    case Panel::wallpaper:size=wallpaperPanelSize();break;
    case Panel::weather:size={508,weatherUi.forecast.current.empty()?106:weatherPanelHeight};break;
    case Panel::fresh:size=freshPanelSize();break;
    case Panel::plugin:size=pluginPanelSize();break;
    case Panel::tray:
        size={330,100+34*std::clamp(trayUi.snapshot?static_cast<int>(trayUi.snapshot->items.size()):0,1,trayRows)};
        break;
    default:return;
    }
    const int w=std::min(p(size.cx),width(screen.rcWork)-p(10)*2);
    const int h=std::min(p(size.cy)-dropdownInset(),dropdownRoom());
    if(w<=0||h<=0)return;
    dropdownVisual.bounds=placeDropdown(w,h);
    RECT intended=dropdownVisual.bounds,old{};
    OffsetRect(&intended,0,static_cast<int>(std::lround(dropdownVisual.pose.offset*p(96)/96.0)));
    GetWindowRect(dropdown,&old);
    const bool dropdownVisible=IsWindowVisible(dropdown)!=FALSE;
    if(!EqualRect(&old,&intended)){
        SetWindowPos(dropdown,HWND_TOPMOST,intended.left,intended.top,w,h,
            SWP_NOACTIVATE|SWP_NOOWNERZORDER|(dropdownVisible?0u:SWP_NOREDRAW));
    }
    if(panel==Panel::weather||panel==Panel::tray||panel==Panel::plugin||panel==Panel::wallpaper||mixerPage()||listPage()||noticePane.window){
        moveDropdownContent(0);
        dropdownVisual.restingControls.clear();
    }
    if(panel==Panel::weather){
        weatherUi.hourSlide.reset();
        const int footerTop=h-p(weatherFooterOffset);
        // Their texts end at the edges of the panel, their plates a little outside.
        const auto foot=[&](int id,bool end){
            const auto control=GetDlgItem(dropdown,detail+id);
            const int side=p(ui::panelInset-ui::rowInset),wide=ui::textWidth(windowText(control),smallFont)+2*p(ui::rowInset);
            SetWindowPos(control,nullptr,end?w-side-wide:side,footerTop,wide,p(26),SWP_NOZORDER|SWP_NOACTIVATE);
        };
        foot(21,false);foot(20,true);
        layoutWeatherHours({0,0,w,h});
        describeWeather();
    }
    if(panel==Panel::tray)layoutTrayPanel(w,h);
    if(panel==Panel::plugin)layoutPluginPanel(w,h);
    if(mixerPage())layoutMixerPanel(w,h);
    if(panel==Panel::wallpaper)layoutWallpaperPanel(w,h);
    if(listPage())layoutListPanel(w,h);
    if(noticePane.window)layoutNoticePanel(w,h);
    const int radius=p(panelCorner());
    if(width(old)!=w||height(old)!=h||dropdownVisual.radius!=radius){
        ui::clipSurface(dropdown,w,h,radius,dropdownVisible);
        dropdownVisual.radius=radius;
    }
    moveDropdownContent(static_cast<int>(std::lround(dropdownVisual.pose.contentOffset*p(96)/96.0)));
    syncSurface(dropdown); // A page change can keep the size and still change the plates.
    if(dropdownVisual.contentOffset)RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    else InvalidateRect(dropdown,nullptr,FALSE);
}

void App::moveDropdownContent(int offset) {
    if(offset==dropdownVisual.contentOffset)return;
    auto& controls=dropdownVisual.restingControls;
    if(controls.empty()){
        for(auto control:panelChildren){
            RECT bounds{};
            if(!GetWindowRect(control,&bounds))continue;
            POINT origin{bounds.left,bounds.top};
            if(ScreenToClient(dropdown,&origin))controls.emplace_back(control,origin);
        }
    }
    constexpr UINT flags=SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSIZE|SWP_NOCOPYBITS|SWP_NOREDRAW;
    if(!controls.empty()){
        auto batch=BeginDeferWindowPos(static_cast<int>(controls.size()));
        for(const auto& [control,origin]:controls){
            if(!batch)break;
            batch=DeferWindowPos(batch,control,nullptr,origin.x,origin.y+offset,0,0,flags);
        }
        if(!batch||!EndDeferWindowPos(batch)){
            for(const auto& [control,origin]:controls)
                if(!SetWindowPos(control,nullptr,origin.x,origin.y+offset,0,0,flags))log(L"Dropdown control move failed");
        }
    }
    dropdownVisual.contentOffset=offset;
    if(!offset)controls.clear();
}

void App::presentDropdown(DropdownPose pose,ui::CapsuleFrameSample* sample) {
    if(!dropdown||IsRectEmpty(&dropdownVisual.bounds))return;
    const BYTE previous=dropdownAlpha(),previousContent=contentAlpha(dropdownGlass);
    const bool visible=IsWindowVisible(dropdown)!=FALSE;
    const int oldOffset=static_cast<int>(std::lround(dropdownVisual.pose.offset*p(96)/96.0));
    if(controlOverview()||mixerPage()||listPage()||noticePane.window||panel==Panel::wallpaper)pose.contentOffset=0; // Keep the controls aligned with their plates.
    dropdownVisual.pose=pose;
    const BYTE alpha=dropdownAlpha();
    if(!alpha){
        dropdownSurface.hide();
        ShowWindow(dropdown,SW_HIDE);
        moveDropdownContent(0);
        return;
    }
    if((alpha==255)!=(previous==255)||!visible){
        const auto style=GetWindowLongPtrW(dropdown,GWL_EXSTYLE);
        SetWindowLongPtrW(dropdown,GWL_EXSTYLE,alpha==255?style&~WS_EX_TRANSPARENT:style|WS_EX_TRANSPARENT);
    }
    const int offset=static_cast<int>(std::lround(pose.offset*p(96)/96.0));
    const int contentOffset=static_cast<int>(std::lround(pose.contentOffset*p(96)/96.0));
    const bool contentMoved=contentOffset!=dropdownVisual.contentOffset;
    const BYTE content=contentAlpha(dropdownGlass);
    if(visible&&previous==alpha&&previousContent==content&&oldOffset==offset&&!contentMoved)return;
    moveDropdownContent(contentOffset);
    RECT bounds=dropdownVisual.bounds;
    OffsetRect(&bounds,0,offset);
    if(content!=previousContent||!visible)
        SetLayeredWindowAttributes(dropdown,paintKey,content,LWA_ALPHA|(dropdownGlass?LWA_COLORKEY:0));
    if(offset!=oldOffset||!visible)
        SetWindowPos(dropdown,nullptr,bounds.left,bounds.top,0,0,
            SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_NOREDRAW);
    if(!visible){
        ShowWindow(dropdown,SW_SHOWNOACTIVATE);
        const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
        syncSurface(dropdown);
        if(sample)sample->surfaceMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
        RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        if(panel!=Panel::fresh)SetForegroundWindow(dropdown);
    }else if(dropdownGlass&&(alpha!=previous||offset!=oldOffset)){
        const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
        const bool presented=dropdownSurface.present(bounds,alpha);
        if(sample)sample->surfaceMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
        if(!presented){
            dropdownGlass=false;
            dropdownSurface.hide();
            SetLayeredWindowAttributes(dropdown,0,alpha,LWA_ALPHA);
            RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
    }
    if(visible&&contentMoved)
        RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

void App::startDropdown(bool opening,bool changingTab) {
    const auto target=ui::panelTarget(opening,changingTab);
    LARGE_INTEGER now{};
    const bool animate=!full&&motionFrequency&&animationsEnabled()&&QueryPerformanceCounter(&now);
    if(animate&&dropdownVisual.motion.started&&ui::samePanelTarget(dropdownVisual.motion.to,target))return;
    logCapsuleTrace(dropdownTrace.get(),L"dropdown",L"retargeted");
    if(!animate||dropdownVisual.pose.opacity==target.opacity){
        dropdownVisual.motion.started=0;
        presentDropdown(target);
        if(ui::panelSwapDue(opening,panel,requestedPanel))changePanel(changingTab);
        return;
    }
    bool prepared{};
    if(opening&&!IsWindowVisible(dropdown)){
        const auto before=now.QuadPart;
        presentDropdown(ui::panelEntrance(changingTab));
        // Let the full fade run after the first layout and its synchronous paint have finished.
        QueryPerformanceCounter(&now);
        prepared=true;
        if(dropdownTrace)log(L"Dropdown prepared in "+std::to_wstring(1000.0*(now.QuadPart-before)/motionFrequency)+L" ms");
    }
    const int duration=ui::panelDuration(opening,changingTab,dropdownVisual.pose.opacity,target.opacity);
    dropdownVisual.motion={dropdownVisual.pose,target,duration,0,now.QuadPart,now.QuadPart,0};
    if(dropdownTrace)dropdownTrace->begin(ticks());
    if(prepared){
        if(motion.active()&&!motionFrames){
            motionStarted=now.QuadPart;
            motionLast=now.QuadPart;
            motionTickStarted=ticks();
            if(capsuleTrace)capsuleTrace->begin(motionTickStarted);
        }
        if(!frameArmed||frameDue<=now.QuadPart){
            if(frameArmed){
                frameArmed=false;
                KillTimer(bar,animationTimer);
            }
            frameDue=0;
        }
    }
    scheduleFrame();
    if(!frameArmed){
        dropdownVisual.motion.started=0;
        presentDropdown(target);
        if(ui::panelSwapDue(opening,panel,requestedPanel))changePanel(changingTab);
    }
}

void App::animateDropdown(long long now) {
    if(!dropdownVisual.motion.started)return;
    const double elapsed=std::max(0LL,now-dropdownVisual.motion.started)*1000.0/motionFrequency;
    const double t=std::min(1.0,elapsed*motionSpeed/dropdownVisual.motion.duration);
    const bool opening=dropdownVisual.motion.to.opacity>dropdownVisual.motion.from.opacity;
    const auto pose=ui::samplePanel(dropdownVisual.motion.from,dropdownVisual.motion.to,t);
    auto* sample=dropdownTrace?dropdownTrace->beginFrame(elapsed):nullptr;
    const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
    const auto paintBefore=sample?sample->paintMs:0.;
    presentDropdown(pose,sample);
    if(sample)sample->layoutMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before)
        -sample->surfaceMs-(sample->paintMs-paintBefore);
    dropdownVisual.motion.maxInterval=std::max(dropdownVisual.motion.maxInterval,1000.0*(now-dropdownVisual.motion.last)/motionFrequency);
    dropdownVisual.motion.last=now;
    ++dropdownVisual.motion.updates;
    if(t<1)return;
    dropdownVisual.motion.started=0;
    logCapsuleTrace(dropdownTrace.get(),L"dropdown",L"settled");
    log(L"Dropdown "+std::wstring(opening?L"opened":dropdownVisual.motion.to.opacity>0?L"turned":L"closed")+L" at "+std::to_wstring(displayHz)+
        L" Hz in "+std::to_wstring(elapsed)+L" ms; updates="+std::to_wstring(dropdownVisual.motion.updates)+
        L"; largest update interval="+std::to_wstring(dropdownVisual.motion.maxInterval)+L" ms");
    if(ui::panelSwapDue(opening,panel,requestedPanel))changePanel(requestedPanel!=Panel::closed);
    else refreshOverview();
}

bool App::overDropdown(POINT position) const {
    if(!dropdown||!IsWindowVisible(dropdown))return false;
    RECT r{};
    GetWindowRect(dropdown,&r);
    return ui::SurfaceShape{width(r),height(r),p(panelCorner())}.contains(position.x-r.left,position.y-r.top);
}

void App::changePanel(bool changingTab) {
    panel=requestedPanel;
    panelModule=panel==Panel::fresh?0:selectedModule;
    refreshRadioPanel=refreshNoticePanel=panelActivated=false;
    if(panel==Panel::calendar){refreshAdditionalClocks();changeCalendarMonth(0);}
    else SetWindowTextW(dropdown,panel==Panel::monitor?L"Luardex システム監視":panel==Panel::control?L"Luardex コントロールセンター":
        panel==Panel::media?L"Luardex メディア":panel==Panel::notice?L"Luardex 通知センター":
        panel==Panel::wallpaper?L"Luardex 壁紙":L"Luardex 詳細");
    if(panel==Panel::control){
        controlPage=requestedControlPage;
        requestRadios();
    }
    if(panel==Panel::weather){
        weatherUi.hourOffset=weatherUi.wheelRemainder=0;
        SetWindowTextW(dropdown,L"Luardex 天気");
        if(weather){weather->update(cfg.city);weatherUi.forecast=weather->values();}
    }else if(dropdownAccessibility)describeWeather();
    if(panel==Panel::tray){
        trayUi.page=0;
        SetWindowTextW(dropdown,L"Luardex 常駐アプリ");
    }
    if(panel==Panel::plugin)SetWindowTextW(dropdown,(L"Luardex "+pluginPanel.name).c_str());
    if(panel==Panel::notice)noticeFreshAfter=noticeSeen; // What came since the panel was open the last time is new.
    if(panel==Panel::notice&&services){services->markRead();snapshot.unread=0;InvalidateRect(barItems[5].button,nullptr,FALSE);}
    if(panel==Panel::media)SetTimer(bar,mediaTimer,230,nullptr);
    else KillTimer(bar,mediaTimer);
    if(panel!=Panel::monitor)telemetry.update(false);
    if(panel==Panel::fresh)nameFreshPanel();
    else awayUi.card.reset();
    panelWidgets();
    if(!noticePane.window&&panel!=Panel::fresh)releaseNoticeIcons();
    refreshDockVisibility();
    if(panel!=Panel::closed){layoutDropdown();startDropdown(true,changingTab);}
    if((panel==Panel::closed||!dropdownVisual.motion.started)&&motion.active()&&!motionFrames){
        LARGE_INTEGER now{};
        if(motionFrequency&&QueryPerformanceCounter(&now)){
            motionStarted=now.QuadPart;
            motionLast=now.QuadPart;
            motionTickStarted=ticks();
            if(capsuleTrace)capsuleTrace->begin(motionTickStarted);
            if(frameArmed&&frameDue&&frameDue<=now.QuadPart){
                frameArmed=false;
                KillTimer(bar,animationTimer);
                frameDue=0;
                scheduleFrame();
            }
        }
    }
    updateWaveActivity();
}

void App::setPanel(Panel next,int module,ControlPage detailPage) {
    if(full&&next!=Panel::closed)return;
    if(next==Panel::notice&&!safe){ // Before the list shows any text.
        showPrivacyShield(lookForCapture());
        syncWidgetShield();
    }
    if(next==Panel::control&&panel==next&&requestedPanel==next&&controlPage!=detailPage)turnControlPage(detailPage);
    if(next==Panel::closed)module=0;
    else if(next==Panel::tray)module=trayModule;
    else if(next==Panel::wallpaper)module=7;
    else if(!module){
        const auto tab=std::find(modulePanels.begin()+2,modulePanels.end(),next);
        if(tab!=modulePanels.end())module=static_cast<int>(tab-modulePanels.begin())+1;
    }
    const int previous=std::exchange(selectedModule,module);
    if(previous!=module){
        if(auto button=moduleButton(previous))InvalidateRect(button,nullptr,FALSE);
        if(auto button=moduleButton(module))InvalidateRect(button,nullptr,FALSE);
    }
    if(next!=Panel::plugin)closePluginPanel(); // Also while it fades out: the plugin stops drawing now.
    if(next==requestedPanel&&!full)return;
    if(next==Panel::tray)trayUi.apps.refreshHidden();
    requestedPanel=next;
    requestedControlPage=detailPage;
    updateWaveActivity();
    dismissAfter=ticks()+300;
    switch(ui::panelTurn(panel,next,Panel::closed,IsWindowVisible(dropdown)!=FALSE)){
    case ui::PanelTurn::reopen:startDropdown(true);break;
    case ui::PanelTurn::close:startDropdown(false);break;
    case ui::PanelTurn::leave:startDropdown(false,true);break;
    case ui::PanelTurn::change:changePanel();break;
    case ui::PanelTurn::none:break;
    }
}
} // namespace dx
