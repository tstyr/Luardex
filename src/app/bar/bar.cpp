#include "app/app.h"
namespace dx {
void App::updateImeIndicator() {
    if (!imeIndicator.button || !IsWindowVisible(bar)) return;
    const auto focus = foregroundIme();
    if (focus.japanese() && !imeReader && !imeReaderFailed) {
        try {
            imeReader = std::make_unique<ImeStatusReader>(bar, imeStatusReady);
        } catch (const std::system_error&) {
            imeReaderFailed = true;
            log(L"IME status worker could not start");
        }
    }
    if (focus.japanese() && imeReader) imeReader->request(focus);
    applyImeIndicator();
}

void App::applyImeIndicator() {
    if (!imeIndicator.button) return;
    const auto focus = foregroundIme();
    const auto shown = imeState.mode;
    imeState.update(!focus.window ? ImeReading::unknown : !focus.japanese() ? ImeReading::notJapanese :
        imeReader ? imeReader->reading(focus) : ImeReading::unreadable, ticks());
    const auto& next = imeState.mode;
    if (shown == next) return;
    const bool visibilityChanged = shown.has_value() != next.has_value();
    SetWindowTextW(imeIndicator.button, next ? (*next ? L"あ" : L"A") : L"");
    if (visibilityChanged) measureBar();
    InvalidateRect(imeIndicator.button, nullptr, FALSE);
}

int App::currentBarRadius() const {
    return p(ui::capsuleHeight)/2;
}

void App::measureBar() {
    constexpr int iconButtonWidth=44;
    const auto previous=barItems;
    const auto previousTray=trayUi.buttons;
    const auto previousIme=imeIndicator;
    const auto previousPlugins=pluginButtons;
    const auto previousDebug=debugButton;
    const auto previousLive=liveUi.buttons;
    const auto& media=snapshot.media;
    clock=clockText();
    auto clockCaption=clock;
    for(const auto& entry:additionalClocks)if(!entry.time.empty())clockCaption+=L"、"+entry.name+L" "+entry.time;
    const std::array<std::wstring,9> captions{uiText(L"検索"),uiText(L"タスクビュー"),
        media.title.empty()?uiText(L"メディア"):media.title,
        L"CPU "+pct(metrics.cpu)+L"   RAM "+pct(metrics.ram),clockCaption,
        snapshot.notices.empty()?uiText(L"通知"):uiText(L"通知")+L" "+std::to_wstring(snapshot.notices.size()),
        uiText(L"操作"),L"",weatherUi.forecast.current.empty()?uiText(L"天気"):weatherUi.forecast.current};
    if(!mediaUi.measuredWidth||mediaUi.measuredTitle!=media.title){
        mediaUi.measuredTitle=media.title;
        const int titleWidth=MulDiv(ui::textWidth(media.title,font),96,std::max(1,p(96)));
        mediaUi.measuredWidth=media.title.empty()?iconButtonWidth:
            std::clamp(titleWidth+mediaTitleLeftInset+mediaTitleRightInset+2,79,207);
    }
    const int clockWidth=additionalClockCount()>1?114:86;
    const std::array<int,9> spans{iconButtonWidth,iconButtonWidth,mediaUi.measuredWidth,99,clockWidth,48,iconButtonWidth,0,108};
    const int maximum=std::max(p(160),std::min(p(960),width(screen.rcMonitor)-p(32)));
    const bool clockOnly=layoutProfile(activeLayout).clockOnly;
    const bool reserveTray=!clockOnly&&trayUi.started&&maximum>=p(clockWidth+iconButtonWidth+barSpacing()*2+38);
    const int trayReserve = reserveTray ? p(38) : 0;
    const int imeWidth = !clockOnly && imeState.mode && maximum - trayReserve >= p(clockWidth + iconButtonWidth + barSpacing() * 2 + 32)
        ? p(32) : 0;
    // The debug button keeps the right end, so it is reserved like the tray before the modules are placed.
    const int debugWidth=!clockOnly&&debugButton.button&&debugMenuShown()&&
        maximum-trayReserve-imeWidth>=p(clockWidth+iconButtonWidth*2+barSpacing()*2)?p(iconButtonWidth):0;
    const int liveWidth=measureLiveButtons(clockOnly?0:
        maximum-trayReserve-imeWidth-debugWidth-p(clockWidth+iconButtonWidth+barSpacing()*2));
    const int regularMaximum = maximum - trayReserve - imeWidth - debugWidth - liveWidth;
    int total=p(barSpacing()*2);
    for (size_t i=0;i<barItems.size();++i) {
        auto& item=barItems[i]; item.size=0;
        if (item.button&&windowText(item.button)!=captions[i]) SetWindowTextW(item.button,captions[i].c_str());
    }
    auto add=[&](int id) {
        auto& item=barItems[id-1];
        if (item.size||total+p(spans[id-1])>regularMaximum) return;
        item.pos=total-p(barSpacing()); item.size=p(spans[id-1]); total+=item.size;
    };
    const int expected=std::accumulate(cfg.modules.begin(),cfg.modules.end(),p(20),[&](int n,int id){return n+p(spans[id-1]);});
    if (expected>regularMaximum) {add(5);add(7);}
    for (int id:cfg.modules) {
        if(clockOnly)break;
        if ((id==3&&!cfg.showMedia)||(id==4&&!cfg.showMetrics)||(id==6&&!cfg.showNotifications)||(id==9&&!cfg.weatherBar)) continue;
        add(id);
    }
    add(5);add(7);
    imeIndicator.pos = total - p(barSpacing());
    imeIndicator.size = imeWidth;
    total += imeWidth;
    total=placeLiveButtons(total);
    if(clockOnly){
        for(auto& button:pluginButtons)button.size=0;
        for(auto& button:trayUi.buttons)button.size=0;
    }else{
        total=measurePluginButtons(total,maximum);
        total=measureTrayButtons(total,maximum-debugWidth);
    }
    debugButton.pos=total-p(barSpacing());
    debugButton.size=debugWidth;
    total+=debugWidth;
    if(motion.targetWidth()==total&&(!motion.active()||animationsEnabled())){
        const auto samePlacement=[](const auto& a,const auto& b){return a.pos==b.pos&&a.size==b.size;};
        const bool moved=!std::equal(previous.begin(),previous.end(),barItems.begin(),samePlacement)||
            !samePlacement(previousIme,imeIndicator)||!samePlacement(previousDebug,debugButton)||
            !std::equal(previousLive.begin(),previousLive.end(),liveUi.buttons.begin(),samePlacement)||
            !std::equal(previousTray.begin(),previousTray.end(),trayUi.buttons.begin(),samePlacement)||
            !std::equal(previousPlugins.begin(),previousPlugins.end(),pluginButtons.begin(),samePlacement);
        if(moved)layoutBar();
        return;
    }
    startBarMotion(total);
}

void App::startBarMotion(int total) {
    logCapsuleTrace(capsuleTrace.get(),L"bar",L"retargeted");
    // Startup still owns the window thread. Show the final width until the frame loop can run.
    motion.retarget(total,ui::widthDuration,initialized&&animationsEnabled());
    if(!motion.active()){
        layoutBar();
        return;
    }
    LARGE_INTEGER stamp{};
    motionStarted=motionFrequency&&QueryPerformanceCounter(&stamp)?stamp.QuadPart:0;
    motionLast=motionStarted;
    motionTickStarted=ticks();
    motionFrames=0;largestFrame=0;
    if(capsuleTrace)capsuleTrace->begin(motionTickStarted);
    scheduleFrame();
}

void App::layoutBar(ui::CapsuleFrameSample* sample) {
    const int w=motion.currentWidth(),h=p(ui::capsuleHeight);
    if(!w)return;
    const auto layoutStart=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
    const int x=screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2,y=screen.rcMonitor.top+p(ui::topInset);
    const RECT bounds{x,y,x+w,y+h};
    RECT old{};GetWindowRect(bar,&old);
    const int oldW=width(old),oldH=height(old);
    const bool resized=oldW!=w||oldH!=h;
    const auto paintBefore=sample?sample->paintMs:0.;
    struct Placement { HWND window; RECT bounds; UINT flags; };
    // The modules, the plugin slots, the tray icons and their expander, the IME indicator, the debug button and the
    // pills for what goes on now.
    std::array<Placement,modules.size()+pluginBarSlots+trayIconSlots+3+livePills> placements{};
    size_t count{};
    RECT dirty{};
    bool mediaVisibilityChanged{};
    constexpr UINT moveFlags=SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS|SWP_NOREDRAW;
    const auto place=[&](const BarItem& item){
        if(!item.button)return;
        const int left=item.pos+(w-motion.targetWidth())/2;
        const bool visible=item.size&&left>=p(3)&&left+item.size<=w-p(3);
        const bool wasVisible=(GetWindowLongPtrW(item.button,GWL_STYLE)&WS_VISIBLE)!=0;
        if(!visible&&!wasVisible)return;
        if(item.button==barItems[2].button&&visible!=wasVisible)mediaVisibilityChanged=true;
        RECT previous{};GetWindowRect(item.button,&previous);
        MapWindowPoints(HWND_DESKTOP,bar,reinterpret_cast<POINT*>(&previous),2);
        if(!visible){
            placements[count++]={item.button,previous,moveFlags|SWP_HIDEWINDOW|SWP_NOMOVE|SWP_NOSIZE};
            UnionRect(&dirty,&dirty,&previous);
            return;
        }
        const RECT next{left,0,left+item.size,h};
        if(wasVisible&&EqualRect(&previous,&next))return;
        placements[count++]={item.button,next,moveFlags|(wasVisible?0u:SWP_SHOWWINDOW)};
        if(wasVisible)UnionRect(&dirty,&dirty,&previous);
        UnionRect(&dirty,&dirty,&next);
    };
    for(const auto& item:barItems)place(item);
    place(imeIndicator);
    for(const auto& item:liveUi.buttons)place(item);
    for(const auto& item:pluginButtons)place(item);
    for(const auto& item:trayUi.buttons)place(item);
    place(debugButton);
    const bool partialGlassResize=motion.active()&&barGlass&&resized&&oldW>0&&oldH==h&&IsWindowVisible(bar);
    if(!EqualRect(&old,&bounds)){
        const bool keepZOrder=motion.active()&&IsWindowVisible(bar)&&(GetWindowLongPtrW(bar,GWL_EXSTYLE)&WS_EX_TOPMOST)!=0;
        UINT barFlags=SWP_NOACTIVATE|SWP_NOOWNERZORDER|(keepZOrder?SWP_NOZORDER:0u);
        if(resized)barFlags|=SWP_NOREDRAW|(partialGlassResize?0u:SWP_NOCOPYBITS);
        SetWindowPos(bar,HWND_TOPMOST,x,y,w,h,barFlags);
        if(resized)ui::clipSurface(bar,w,h,currentBarRadius(),false);
        const auto surfaceStart=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
        syncSurface(bar);
        if(sample)sample->surfaceMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-surfaceStart);
    }
    if(count){
        auto batch=BeginDeferWindowPos(static_cast<int>(count));
        for(size_t i=0;batch&&i<count;++i){
            const auto& [window,area,flags]=placements[i];
            batch=DeferWindowPos(batch,window,nullptr,area.left,area.top,width(area),height(area),flags);
        }
        if(!batch||!EndDeferWindowPos(batch)){
            for(size_t i=0;i<count;++i){
                const auto& [window,area,flags]=placements[i];
                SetWindowPos(window,nullptr,area.left,area.top,width(area),height(area),flags);
            }
        }
    }
    // Child pixels in the composited bar can survive a move. Repaint the vacated and new areas
    // after the final geometry is in place, before presenting another animation frame.
    if(partialGlassResize){
        if(w>oldW){
            const RECT exposed{oldW,0,w,h};
            UnionRect(&dirty,&dirty,&exposed);
        }
        if(!IsRectEmpty(&dirty))RedrawWindow(bar,&dirty,nullptr,
            RDW_INVALIDATE|RDW_NOERASE|(count?RDW_ALLCHILDREN:0u)|RDW_UPDATENOW);
    }else if(resized||count)RedrawWindow(bar,resized?nullptr:&dirty,nullptr,
        RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    alignDropdown();
    if(!motion.active()||mediaVisibilityChanged)updateSpectrumActivity();
    if(sample)sample->layoutMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-layoutStart)
        -sample->surfaceMs-(sample->paintMs-paintBefore);
}

void App::scheduleFrame() {
    if(frameArmed)return;
    LARGE_INTEGER now{};
    if(frameClock&&motionFrequency&&QueryPerformanceCounter(&now)){
        const auto period=std::max(1LL,motionFrequency/std::max(30u,displayHz));
        if(!frameDue||frameDue>now.QuadPart+period||now.QuadPart-frameDue>=period)frameDue=now.QuadPart+period;
        else if(frameDue<=now.QuadPart)frameDue+=period;
        LARGE_INTEGER due{};
        due.QuadPart=-std::max(1LL,(frameDue-now.QuadPart)*10'000'000/motionFrequency);
        if(SetWaitableTimer(frameClock,&due,0,nullptr,nullptr,FALSE)){
            frameArmed=true;
            // A menu or a message box runs its own loop, which never waits on frameClock. This timer keeps
            // the animation going there; while the clock is served, animate() stops it before it fires.
            SetTimer(bar,animationTimer,2000/std::max(30u,displayHz)+1,nullptr);
            return;
        }
        CloseHandle(frameClock);frameClock=nullptr;
    }
    frameArmed=SetTimer(bar,animationTimer,8,nullptr)!=0;
    if(!frameArmed)log(L"Capsule timer unavailable");
}

void App::animate() {
    if(exiting)return; // The windows and surfaces are gone, but the frame clock may still have fired.
    const FrameScope probe{*this};
    frameArmed=false;
    KillTimer(bar,animationTimer);
    LARGE_INTEGER frame{};
    const bool hasCounter=motionFrequency&&QueryPerformanceCounter(&frame);
    if(motion.active()){
        const bool timed=hasCounter&&motionStarted;
        const double age=timed?1000.0*(frame.QuadPart-motionStarted)/motionFrequency:static_cast<double>(ticks()-motionTickStarted);
        if(timed&&motionLast&&motionFrames)largestFrame=std::max(largestFrame,1000.0*(frame.QuadPart-motionLast)/motionFrequency);
        motionLast=frame.QuadPart;++motionFrames;
        motion.advance(age*motionSpeed);
        layoutBar(capsuleTrace?capsuleTrace->beginFrame(age):nullptr);
        if(!motion.active()){
            logCapsuleTrace(capsuleTrace.get(),L"bar",L"settled");
            log(L"Capsule settled "+std::to_wstring(motion.currentWidth())+L"x"+std::to_wstring(p(ui::capsuleHeight))+
                L" in "+std::to_wstring(static_cast<int>(age))+L" ms; frames="+std::to_wstring(motionFrames)+
                L"; largest interval="+std::to_wstring(static_cast<int>(std::round(largestFrame)))+L" ms");
        }
    }
    if(hasCounter){animateDropdown(frame.QuadPart);animateWave(frame.QuadPart);}
    animateAmbient();
    animateGridScroll();
    animateLauncher();
    animateSearchReveal();
    animateLauncherFades();
    animateDockMove();
    animateWeatherHours();
    animateNoticeStack();
    if(wallpaper&&wallpaper->fading()){
        if(animationsEnabled()&&!full)wallpaper->advanceFade(ticks());
        else wallpaper->cancelFade();
    }
    const auto scrollTime=ui::SettingsScrollMotion::Clock::now();
    const auto settleScroll=[this](SettingsPane& pane) {
        if(!pane.motion.active())return;
        const int target=pane.motion.target;
        pane.motion={};
        scrollSettings(pane,target);
    };
    for(auto* pane:{&settingsNav,&settingsBody,&storeBody}){
        if(!pane->motion.active())continue;
        if(animationsEnabled())scrollSettings(*pane,pane->motion.advance(scrollTime));
        else settleScroll(*pane);
    }
    if(motion.active()||dropdownVisual.motion.started||mediaUi.waveMoving||launcherUi.started||searchReveal||dockUi.moveStarted||launcherUi.gridScrollMotion.active||weatherUi.hourSlide||launcherFading()||
        settingsNav.motion.active()||settingsBody.motion.active()||storeBody.motion.active()||noticePane.stackMotion.started||
        mediaUi.ambient.active()||(wallpaper&&wallpaper->fading()))scheduleFrame();
    if(!frameArmed){
        if(mediaUi.ambient.active()){mediaUi.ambient.finish();showAmbientAccent();ambientSettled();}
        finishNoticeStack();
        if(wallpaper&&wallpaper->fading())wallpaper->cancelFade();
        frameDue=0;weatherUi.hourSlide.reset();
        if(launcherUi.gridScrollMotion.active)scrollGrid(launcherUi.gridScrollTarget,false);
        if(launcherUi.started)finishLauncherMotion();
        if(searchReveal){
            searchReveal.reset();searchRevealAmount=1.;
            if(toolList)InvalidateRect(toolList,nullptr,FALSE);
        }
        finishLauncherFades();
        if(dockUi.moveStarted)finishDockMove();
        settleScroll(settingsNav);
        settleScroll(settingsBody);
        settleScroll(storeBody);
    }
}

void App::mainCommand(int id) {
    switch(id) {
    case 1: showTool(Tool::search); break;
    case 2:{
        const auto now=ticks();
        if(taskViewAt&&now-taskViewAt<GetDoubleClickTime())break;
        setPanel(Panel::closed);
        // Invoke Task View through the same shortcut as the Windows keyboard.
        INPUT keys[4]{};
        for(auto& key:keys)key.type=INPUT_KEYBOARD;
        keys[0].ki={VK_LWIN,0,KEYEVENTF_EXTENDEDKEY,0,0};
        keys[1].ki.wVk=VK_TAB;
        keys[2].ki={VK_TAB,0,KEYEVENTF_KEYUP,0,0};
        keys[3].ki={VK_LWIN,0,KEYEVENTF_EXTENDEDKEY|KEYEVENTF_KEYUP,0,0};
        const UINT sent=SendInput(4,keys,sizeof(INPUT));
        if(sent==4)taskViewAt=now;
        else {
            const DWORD error=GetLastError();
            // If only part of the shortcut was accepted, release the keys it pressed.
            if(sent==2)SendInput(2,keys+2,sizeof(INPUT));
            else if(sent>0)SendInput(1,keys+3,sizeof(INPUT));
            log(L"Task View keyboard shortcut failed: "+std::to_wstring(error));
        }
        break;
    }
    case 4:{
        setPanel(Panel::closed);
        wchar_t directory[MAX_PATH]{};
        const auto size=GetSystemDirectoryW(directory,static_cast<UINT>(std::size(directory)));
        if(size&&size<std::size(directory))launchTarget((fs::path(directory)/L"Taskmgr.exe").wstring());
        else log(L"Task Manager launch failed: Windows system directory unavailable");
        break;
    }
    default:{
        const auto selected=modulePanels[id-1];
        setPanel(id==selectedModule?Panel::closed:selected,id);
        break;
    }
    }
}

void App::drawBar(HDC dc,RECT area) {
    const auto& c=palette();
    if(barGlass&&clearBrush)FillRect(dc,&area,clearBrush);
    else ui::fill(dc,area,barGlass?paintKey:c.base);
    if(!barGlass)ui::card(dc,area,currentBarRadius(),CLR_INVALID,c.line);
}

void App::drawBarButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    auto cardBox=paint.cardBox;
    const auto tint=paint.tint;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const int top=p(3);
    cardBox.top+=top;cardBox.bottom-=top;
    const bool open=id==selectedModule;
    if(open||pressed||focused)
        ui::card(dc,cardBox,p(ui::groupRadius),open?ui::mix(c.raised,c.accent,.10):pressed?c.hover:CLR_INVALID,
            open?c.accent:focused?c.focus:CLR_INVALID);
    const auto glyph=moduleGlyphs[id-1];
    // The accent marks the open module; the icons are otherwise the text colour.
    const auto ink=open?c.accent:tint;
    const auto iconBox=[&](int size){return symbolAt(p(barIconSlot)+(p(barIconSlotSize)-p(size))/2,(height(r)-p(size))/2,p(size));};
    const RECT text{p(barTextInset),0,r.right-p(4),r.bottom};
    if(id==3&&!snapshot.media.title.empty()){
        const RECT titleArea{p(mediaTitleLeftInset),0,r.right-p(mediaTitleRightInset),r.bottom};
        if(mediaUi.art){
            drawArtwork(dc,iconBox(barIconSlotSize));
            surfaceText(dc,caption,titleArea,font,tint);
        }else ui::onePass(dc,r,[&]{
            ui::icon(dc,glyph,iconBox(barGlyph),ink);
            surfaceText(dc,caption,titleArea,font,tint);
        });
        drawSpectrum(dc,r);
    }else if(id==4){
        // Two rows: the names in one column and the figures right-aligned in another, so that
        // they do not shift as the figures change.
        const int rowHeight=p(16),middle=r.top+height(r)/2;
        const auto row=[&](const wchar_t* name,int value,int top){
            surfaceText(dc,name,{text.left,top,r.right-p(8),top+rowHeight},smallFont,c.quiet);
            ui::label(dc,pct(value),{text.left,top,r.right-p(8),top+rowHeight},smallFont,tint,
                DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
        };
        // The figures change almost every second, and this is most of what the idle shell draws.
        ui::onePass(dc,r,[&]{
            ui::icon(dc,glyph,iconBox(barGlyph),ink);
            row(L"CPU",metrics.cpu,middle-rowHeight);
            row(L"RAM",metrics.ram,middle);
        });
    }else if(id==5||id==9){
        ui::onePass(dc,r,[&]{
            ui::icon(dc,glyph,iconBox(barGlyph),ink);
            if(id==5){
                std::wstring extra;
                for(const auto& entry:additionalClocks)if(!entry.time.empty()){
                    if(!extra.empty())extra+=L"  ";
                    extra+=entry.time;
                }
                if(extra.empty())surfaceText(dc,clock,text,mono,tint);
                else{
                    surfaceText(dc,clock,{text.left,top+p(1),text.right,top+p(17)},mono,tint);
                    surfaceText(dc,extra,{text.left,top+p(17),text.right,top+p(33)},smallFont,c.quiet);
                }
            }else surfaceText(dc,caption,text,font,tint);
        });
    }else {
        paint.centered(glyph,p(barGlyph),ink);
        if(id==6&&snapshot.unread){
            // Sits on the bell's upper right corner and grows only as wide as its figure.
            const std::wstring count=snapshot.unread>9?L"9+":std::to_wstring(snapshot.unread);
            const int size=p(14),wide=std::max(size,ui::textWidth(count,smallFont)+p(6));
            const int left=std::min<int>(width(r)/2+p(2),r.right-wide),upper=(height(r)-p(barGlyph))/2-p(5);
            const RECT badge{left,upper,left+wide,upper+size};
            ui::card(dc,badge,size/2,c.accent,c.base);
            ui::label(dc,count,badge,smallFont,c.base,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        }
    }
}
} // namespace dx
