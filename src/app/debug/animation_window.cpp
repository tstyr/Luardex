#include "app/app.h"
#include "graphics/panel_motion.h"

// The animation window of the debug menu. Each replay is a short list of steps that set off one of the
// shell's own movements; the steps wait for the movement at the chosen speed, and the frame probe records
// the frames of the bar, dropdown, Dock and tool loops meanwhile.
namespace dx {
namespace {
constexpr wchar_t debugAnimationClass[]=L"DesktopExtension.DebugAnimation";
constexpr UINT_PTR replayTimer=1;
constexpr int windowWidth=460, windowHeight=770;
constexpr int speedBase=10, loopId=20, stopId=21, replayBase=30;
constexpr std::array<double,4> speeds{1.0,0.5,0.25,0.1};
constexpr std::array<const wchar_t*,4> speedNames{L"×1",L"×0.5",L"×0.25",L"×0.1"};
struct ReplayInfo { const wchar_t* name; const wchar_t* note; };
constexpr std::array<ReplayInfo,6> replays{{
    {L"バーの伸縮",L"カプセルを縮めてから元の幅に戻します"},
    {L"パネルの開閉",L"操作センターを開いて閉じます"},
    {L"パネルのタブ切替",L"操作センターからカレンダー、天気へ切り替えます"},
    {L"Dock の出入り",L"Dock を沈めてから戻します（隠れていれば先に出します）"},
    {L"検索の開閉",L"検索を開いて閉じます（設定ウィンドウは閉じます）"},
    {L"ランチャーの開閉",L"アプリ一覧を開いて閉じます（設定ウィンドウは閉じます）"},
}};
constexpr int rowTop=208, rowHeight=46;

std::wstring milliseconds(double value) {
    wchar_t text[32]{};
    swprintf_s(text,L"%.1f ms",value);
    return text;
}
}

void App::showDebugAnimation() {
    if(!debugMenuShown())return;
    if(debugAnimation){
        ShowWindow(debugAnimation,SW_SHOWNORMAL);
        SetForegroundWindow(debugAnimation);
        return;
    }
    static bool registered=false;
    if(!registered){
        WNDCLASSW type{};
        type.hInstance=instance();type.lpszClassName=debugAnimationClass;type.lpfnWndProc=debugAnimationProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);type.hIcon=LoadIconW(instance(),MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&type)){log(L"Debug animation window class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        registered=true;
    }
    const DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN;
    RECT frame{0,0,p(windowWidth),p(windowHeight)};
    AdjustWindowRectExForDpi(&frame,style,FALSE,0,dpi);
    debugAnimation=CreateWindowExW(0,debugAnimationClass,L"Luardex アニメーション確認",style,
        screen.rcWork.left+p(40),screen.rcWork.top+p(40),width(frame),height(frame),nullptr,nullptr,instance(),this);
    if(!debugAnimation){log(L"Debug animation window could not be created");return;}
    const BOOL dark=!lightTheme();
    DwmSetWindowAttribute(debugAnimation,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    for(size_t i=0;i<speeds.size();++i)button(debugAnimation,speedNames[i],speedBase+static_cast<int>(i),0,0,1);
    button(debugAnimation,L"繰り返し",loopId,0,0,1);
    button(debugAnimation,L"停止",stopId,0,0,1);
    for(size_t i=0;i<replays.size();++i)button(debugAnimation,L"再生",replayBase+static_cast<int>(i),0,0,1);
    layoutDebugAnimation();
    ShowWindow(debugAnimation,SW_SHOWNORMAL);
    log(L"Debug animation window opened");
}

void App::closeDebugWindows() {
    if(debugAnimation)DestroyWindow(debugAnimation);
    if(debugComponents)DestroyWindow(debugComponents);
    if(debugViews)DestroyWindow(debugViews);
    if(debugAppearance)DestroyWindow(debugAppearance);
}

void App::layoutDebugAnimation() {
    if(!debugAnimation)return;
    const auto place=[&](int id,int x,int y,int w,int h){
        if(const auto control=GetDlgItem(debugAnimation,id))
            SetWindowPos(control,nullptr,p(x),p(y),p(w),p(h),SWP_NOZORDER|SWP_NOACTIVATE);
    };
    for(int i=0;i<static_cast<int>(speeds.size());++i)place(speedBase+i,24+i*62,110,58,32);
    place(loopId,278,110,100,32);
    place(stopId,382,110,54,32);
    for(int i=0;i<static_cast<int>(replays.size());++i)place(replayBase+i,360,rowTop+i*rowHeight+6,76,32);
}

LRESULT CALLBACK App::debugAnimationProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    return self?self->debugAnimationMessage(hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}

LRESULT App::debugAnimationMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:paintDebugAnimation(hwnd);return 0;
    case WM_DRAWITEM:drawDebugAnimationButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_COMMAND:{
        const int id=LOWORD(w);
        if(HIWORD(w)!=BN_CLICKED)break;
        if(id>=speedBase&&id<speedBase+static_cast<int>(speeds.size())){
            motionSpeed=speeds[static_cast<size_t>(id-speedBase)];
            log(L"Debug motion speed "+std::wstring(speedNames[static_cast<size_t>(id-speedBase)]));
        }else if(id==loopId)debugLoop=!debugLoop;
        else if(id==stopId)stopDebugReplay();
        else if(id>=replayBase&&id<replayBase+static_cast<int>(replays.size()))startDebugReplay(id-replayBase);
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    case WM_TIMER:
        if(w==replayTimer){stepDebugReplay();return 0;}
        break;
    case WM_DPICHANGED:{
        const auto* next=reinterpret_cast<const RECT*>(l);
        SetWindowPos(hwnd,nullptr,next->left,next->top,width(*next),height(*next),SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_CLOSE:DestroyWindow(hwnd);return 0;
    case WM_DESTROY:
        // Nothing of the debug window stays behind: the speed is normal again and the probe is off.
        stopDebugReplay();
        frameProbe.disarm();
        motionSpeed=1.0;
        debugAnimation=nullptr;
        log(L"Debug animation window closed");
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

void App::startDebugReplay(int which) {
    if(!debugAnimation||which<0||which>=static_cast<int>(replays.size()))return;
    stopDebugReplay(); // A replay cut short must not leave anything moved.
    debugReplayKind=which;debugReplayStep=0;debugLastReplay=which;debugReplayNote.clear();
    frameProbe.arm();
    stepDebugReplay();
}

void App::stopDebugReplay() {
    if(!debugAnimation)return;
    KillTimer(debugAnimation,replayTimer);
    if(debugReplayKind>=0)frameProbe.disarm();
    // The Dock replay sinks a shown Dock; nothing else would raise it again while it stays shown.
    if(debugReplayKind==3&&dockUi.shown){
        dockUi.from=dockUi.offset;dockUi.to=0;dockUi.animationStarted=ticks();
        SetTimer(bar,dockTimer,10,nullptr);
    }
    debugReplayKind=-1;debugReplayStep=0;
}

// Runs the next step of the replay and waits until its movement has ended at the current speed.
void App::stepDebugReplay() {
    if(!debugAnimation)return;
    KillTimer(debugAnimation,replayTimer);
    const int step=debugReplayStep++;
    const auto scaled=[&](double ms){return static_cast<UINT>(std::lround(ms/motionSpeed));};
    const UINT settle=260; // Real time after a movement, for the last frame and a pause between steps.
    std::optional<UINT> wait;
    switch(debugReplayKind){
    case 0: // The capsule shrinks and grows back.
        if(step==0){startBarMotion(std::max(p(160),motion.targetWidth()*55/100));wait=scaled(ui::widthDuration)+settle;}
        else if(step==1){measureBar();wait=scaled(ui::widthDuration)+settle;}
        break;
    case 1: // A panel opens and closes.
        if(step==0){setPanel(Panel::control);wait=scaled(ui::panelDuration(true,false,0,1))+settle+400;}
        else if(step==1){setPanel(Panel::closed);wait=scaled(ui::panelDuration(false,false,1,0))+settle;}
        break;
    case 2: { // An open panel changes tab.
        constexpr std::array tabs{Panel::control,Panel::calendar,Panel::weather,Panel::closed};
        if(step<static_cast<int>(tabs.size())){
            const bool closing=tabs[static_cast<size_t>(step)]==Panel::closed;
            setPanel(tabs[static_cast<size_t>(step)]);
            wait=scaled(2.0*ui::panelDuration(!closing,!closing&&step>0,closing?1:0,closing?0:1))+settle+300;
        }
        break;
    }
    case 3: // The Dock sinks and rises again, without changing whether it is shown.
        if(step==0){
            if(!dockMotionEnabled())debugReplayNote=L"動きが無効のため、Dock はすぐに移動します";
            // A hidden Dock is brought up first, as the edge of the screen does, and kept up for the replay.
            const UINT rising=dockUi.shown&&IsWindowVisible(dock)?0:scaled(ui::dockDuration)+settle;
            dockUi.forced=true;dockUi.insideAt=ticks();
            dockUi.visibleUntil=dockUi.insideAt+rising+scaled(ui::dockDismissDuration+ui::dockDuration)+4*settle+1500;
            refreshDockVisibility();
            if(!dockUi.shown){debugReplayNote=L"全画面表示中などで Dock を表示できません";break;}
            wait=rising?rising:1;
        }else if(step==1&&dockUi.shown){
            dockUi.from=dockUi.offset;dockUi.to=static_cast<double>(p(68));dockUi.animationStarted=ticks();
            SetTimer(bar,dockTimer,10,nullptr);
            wait=scaled(ui::dockDismissDuration)+settle;
        }else if(step==2&&dockUi.shown){
            dockUi.from=dockUi.offset;dockUi.to=0;dockUi.animationStarted=ticks();
            SetTimer(bar,dockTimer,10,nullptr);
            wait=scaled(ui::dockDuration)+settle;
        }
        break;
    case 4: // The search window fades in and out.
        if(step==0){showTool(Tool::search);wait=scaled(ui::fadeDuration)+settle+400;}
        else if(step==1&&tool&&toolType==Tool::search){closeTool();wait=scaled(ui::fadeDuration)+settle;}
        break;
    case 5: // The launcher opens and closes at its own speed setting.
        if(step==0){
            showTool(Tool::apps);
            wait=scaled(190.0*100/cfg.launcherSpeed)+settle+600;
        }else if(step==1&&tool&&toolType==Tool::apps){
            closeTool();
            wait=scaled(140.0*100/cfg.launcherSpeed)+settle;
        }
        break;
    default:break;
    }
    if(wait&&SetTimer(debugAnimation,replayTimer,*wait,nullptr))return;
    // The replay has ended, or a step could not be timed.
    frameProbe.disarm();
    const int finished=debugReplayKind;
    debugReplayKind=-1;debugReplayStep=0;
    if(debugLoop&&finished>=0&&debugReplayNote.empty())startDebugReplay(finished);
    InvalidateRect(debugAnimation,nullptr,FALSE);
}

void App::paintDebugAnimation(HWND hwnd) {
    PAINTSTRUCT ps{};
    const auto dc=BeginPaint(hwnd,&ps);
    RECT area{};GetClientRect(hwnd,&area);
    const auto c=palette();
    bufferedPaint(dc,area,[&](HDC out){
        ui::fill(out,area,c.base);
        const int right=area.right-p(24);
        ui::label(out,L"アニメーション確認",{p(24),p(18),right,p(48)},heading,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        const bool enabled=animationsEnabled();
        ui::label(out,enabled?L"動きは有効です。速度はこのウィンドウを閉じると ×1 に戻ります。":
            L"動きは無効です（Windows のアニメーション効果か「動きを減らす」）。再生してもすぐに終わります。",
            {p(24),p(52),right,p(92)},smallFont,enabled?c.quiet:c.accent,DT_WORDBREAK|DT_NOPREFIX);
        ui::label(out,L"速度",{p(24),p(92),p(200),p(108)},smallFont,c.quiet,DT_SINGLELINE|DT_NOPREFIX);
        ui::label(out,L"再生",{p(278),p(92),right,p(108)},smallFont,c.quiet,DT_SINGLELINE|DT_NOPREFIX);
        ui::fill(out,{p(24),p(160),right,p(160)+1},c.line);
        ui::label(out,L"アニメーション",{p(24),p(176),right,p(200)},bold,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        for(size_t i=0;i<replays.size();++i){
            const int top=p(rowTop+static_cast<int>(i)*rowHeight);
            const bool playing=debugReplayKind==static_cast<int>(i);
            if(playing)ui::card(out,{p(16),top,right+p(8),top+p(rowHeight-2)},p(10),c.hover);
            ui::label(out,replays[i].name,{p(24),top+p(4),p(352),top+p(24)},font,playing?c.accent:c.text,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
            ui::label(out,replays[i].note,{p(24),top+p(24),p(352),top+p(42)},smallFont,c.quiet,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
        }
        int y=rowTop+static_cast<int>(replays.size())*rowHeight+10;
        ui::fill(out,{p(24),p(y),right,p(y)+1},c.line);
        y+=14;
        const auto& r=frameProbe.result();
        std::wstring title=L"フレーム計測";
        if(debugLastReplay>=0)title+=L"　"+std::wstring(replays[static_cast<size_t>(debugLastReplay)].name)+
            (frameProbe.active()?L"（再生中）":L"");
        ui::label(out,title,{p(24),p(y),right,p(y+24)},bold,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        y+=30;
        if(!debugReplayNote.empty()){
            ui::label(out,debugReplayNote,{p(24),p(y),right,p(y+20)},smallFont,c.accent,DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
            y+=22;
        }
        const std::array<std::pair<const wchar_t*,std::wstring>,7> rows{{
            {L"表示",std::to_wstring(displayHz)+L" Hz（"+milliseconds(1000.0/std::max(1u,displayHz))+L"）"},
            {L"フレーム数",std::to_wstring(r.frames)+L"（"+milliseconds(r.span)+L"）"},
            {L"平均間隔",milliseconds(r.meanInterval)},
            {L"最大間隔",milliseconds(r.largestInterval)},
            {L"最大遅延",milliseconds(r.largestDelay(displayHz))},
            {L"処理時間（平均）",milliseconds(r.meanWork)},
            {L"処理時間（最大）",milliseconds(r.largestWork)},
        }};
        for(const auto& [name,value]:rows){
            ui::label(out,name,{p(24),p(y),p(200),p(y+20)},font,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            ui::label(out,value,{p(200),p(y),right,p(y+20)},mono,c.text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
            y+=22;
        }
    });
    EndPaint(hwnd,&ps);
}

void App::drawDebugAnimationButton(const DRAWITEMSTRUCT& item) {
    const auto c=palette();
    const int id=static_cast<int>(item.CtlID);
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT);
    const bool selected=(id>=speedBase&&id<speedBase+static_cast<int>(speeds.size())&&
        motionSpeed==speeds[static_cast<size_t>(id-speedBase)])||(id==loopId&&debugLoop)||
        (id>=replayBase&&debugReplayKind==id-replayBase);
    ui::fill(item.hDC,item.rcItem,c.base);
    RECT box=item.rcItem;
    InflateRect(&box,-p(1),-p(1));
    const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
    ui::card(item.hDC,box,p(9),pressed||hover?c.hover:selected?ui::mix(c.raised,c.accent,.16):c.raised,
        focused?c.focus:selected?c.accent:c.line);
    std::wstring caption=windowText(item.hwndItem);
    if(id==loopId)caption+=debugLoop?L" オン":L" オフ";
    ui::label(item.hDC,caption,box,font,selected?c.accent:c.text,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOPREFIX);
}

} // namespace dx
