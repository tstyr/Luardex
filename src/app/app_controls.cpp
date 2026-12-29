#include "app/app.h"

namespace dx {
HWND App::window(const wchar_t* cls,const wchar_t* title,DWORD style,DWORD ex,int w,int h) {
    return CreateWindowExW(ex,cls,title,style,CW_USEDEFAULT,CW_USEDEFAULT,w,h,nullptr,nullptr,instance(),this);
}

HWND App::child(HWND parent,const wchar_t* cls,const wchar_t* value,int id,int x,int y,int w,int h,DWORD style,bool visible) {
    if(!lstrcmpiW(cls,TRACKBAR_CLASSW))style=sliderStyle(style);
    auto control=CreateWindowExW(0,cls,value,WS_CHILD|(visible?WS_VISIBLE:0)|style,p(x),p(y),p(w),p(h),parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance(),nullptr);
    if (control) SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(lstrcmpiW(cls,L"EDIT")?font:editFont),TRUE);
    return control;
}

HWND App::button(HWND parent,const wchar_t* text,int id,int x,int y,int w,int h) {
    // Dock buttons slide past one another, and a color-keyed surface must not let one paint over the next.
    // On the preview the close button lies on the button of its window.
    const DWORD style=BS_OWNERDRAW|WS_TABSTOP|BS_NOTIFY|(parent==bar||parent==dock||parent==preview?WS_CLIPSIBLINGS:0);
    auto handle=child(parent,L"BUTTON",text,id,x,y,w,h,style,true);
    if(handle) {
        SetWindowSubclass(handle,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
    }
    return handle;
}

HICON App::icon(const std::wstring& path) {
    return icons.get(path,targetIcon);
}

bool App::tracksButtonHover(HWND target) const {
    const auto parent=GetParent(target);
    if(parent==bar)return false;
    // The control centre overview and the media panel show hover as a plate (updateControlHover).
    if(parent==dropdown)return panel!=Panel::media&&(panel!=Panel::control||mixerPage()||listPage());
    return toolType!=Tool::settings||
        (parent!=tool&&parent!=settingsBody.window&&parent!=settingsNav.window);
}

LRESULT CALLBACK App::buttonSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_GETOBJECT)
        if(const auto answer=app.answerAutomation(hwnd,w,l))return *answer;
    if(GetParent(hwnd)==app.dock) {
        if(msg==WM_MOUSEMOVE){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
            app.updateDockHover();
        }
        if(msg==WM_MOUSELEAVE)app.updateDockHover();
        if(msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN)app.closePreview();
        if(msg==WM_LBUTTONDOWN){app.dockUi.dragItem=GetDlgCtrlID(hwnd)-dockId;GetCursorPos(&app.dockUi.dragOrigin);app.dockUi.dragActive=false;}
        if(msg==WM_MOUSEMOVE&&app.dockUi.dragItem>0&&(w&MK_LBUTTON)){
            POINT cursor{};GetCursorPos(&cursor);
            if(!app.dockUi.dragActive&&(std::abs(cursor.x-app.dockUi.dragOrigin.x)>app.p(8)||std::abs(cursor.y-app.dockUi.dragOrigin.y)>app.p(8))){
                app.dockUi.dragActive=true;app.dockUi.menuOpen=true;app.closePreview();
                app.beginDockDrag(hwnd);
            }
            if(app.dockUi.dragActive)app.moveDockDrag();
        }
        if(msg==WM_LBUTTONUP){
            const int source=std::exchange(app.dockUi.dragItem,-1);
            if(app.dockUi.dragActive){
                // Which slot the app lands in is read before the buttons move again.
                app.dockUi.dragItem=source;
                const int insertion=app.endDockDrag();
                app.dockUi.dragItem=-1;
                app.dockUi.menuOpen=false;
                SendMessageW(hwnd,WM_CANCELMODE,0,0);
                if(insertion>0)app.reorderDock(source,insertion);
                return 0;
            }
        }
        if(msg==WM_CAPTURECHANGED&&app.dockUi.dragActive){app.endDockDrag();app.dockUi.menuOpen=false;app.dockUi.dragItem=-1;}
        if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,buttonSkin,key);
        return DefSubclassProc(hwnd,msg,w,l);
    }
    if((msg==WM_MOUSEMOVE||msg==WM_MOUSELEAVE)&&GetParent(hwnd)==app.dropdown&&app.plateHover()){
        if(msg==WM_MOUSEMOVE){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
        }
        app.updateControlHover();
    }
    if(GetPropW(hwnd,ui::surfaceHoverControl)){
        if(msg==WM_MOUSEMOVE&&app.trayHoverTarget!=hwnd){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
            app.hoverTray(hwnd);
        }
        if(msg==WM_MOUSELEAVE&&app.trayHoverTarget==hwnd)app.hoverTray(nullptr);
    }
    if(msg==WM_MOUSEMOVE&&app.tracksButtonHover(hwnd)&&!GetPropW(hwnd,buttonHover)){
        SetPropW(hwnd,buttonHover,reinterpret_cast<HANDLE>(1));
        TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&event);InvalidateRect(hwnd,nullptr,FALSE);
        if(app.gridTooltip&&app.launcherScreen()&&GetParent(hwnd)==app.gridViewport){
            const int id=GetDlgCtrlID(hwnd);
            if(id>=gridItemId&&id<gridItemId+gridMaxItems){
                TTTOOLINFOW tip{sizeof(tip)};
                tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
                tip.hwnd=app.gridViewport;
                tip.uId=reinterpret_cast<UINT_PTR>(hwnd);
                if(!SendMessageW(app.gridTooltip,TTM_GETTOOLINFOW,0,reinterpret_cast<LPARAM>(&tip))){
                    // A tile becomes a tooltip tool when it is first pointed at, without delaying the first frame.
                    tip.lpszText=LPSTR_TEXTCALLBACKW;
                    if(SendMessageW(app.gridTooltip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip))){
                        const auto point=GetMessagePos();
                        MSG move{hwnd,msg,w,l,static_cast<DWORD>(GetMessageTime()),{GET_X_LPARAM(point),GET_Y_LPARAM(point)}};
                        SendMessageW(app.gridTooltip,TTM_RELAYEVENT,0,reinterpret_cast<LPARAM>(&move));
                    }
                }
            }
        }
    }
    if(msg==WM_MOUSELEAVE&&RemovePropW(hwnd,buttonHover)){
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    if(msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN){
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
    }
    if(msg==WM_NCDESTROY){
        RemovePropW(hwnd,ui::immediateSurfaceClick);
        RemovePropW(hwnd,ui::surfaceHoverControl);
        if(app.dropdownHover==hwnd)app.dropdownHover=nullptr;
        RemovePropW(hwnd,buttonHover); RemoveWindowSubclass(hwnd,buttonSkin,key);
    }
    return DefSubclassProc(hwnd,msg,w,l);
}

void App::animateSettingsSlider() {
    const auto control=settingsSliderSlide.window;
    if(control&&IsWindowVisible(control))InvalidateRect(control,nullptr,FALSE);
    if(!control||!IsWindowVisible(control)||motionSince(settingsSliderSlide.start)>=ui::segmentSlideMs){
        KillTimer(bar,settingsSliderTimer);
        settingsSliderSlide={};
    }
}

// The native trackbar looks for presses on its own thumb, which is narrower than the knob drawn here and
// elsewhere, so the mouse is handled over the whole control. Keys and the wheel stay with the trackbar.
// The parent hears TB_THUMBTRACK while the value moves and TB_ENDTRACK once the drag is over.
bool App::sliderDragInput(HWND control,UINT msg,LPARAM l) {
    const bool press=msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK;
    const bool drag=sliderDrag.window==control&&
        (msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP||msg==WM_CANCELMODE||msg==WM_CAPTURECHANGED);
    // The trackbar messages sent below come back through here and must reach the trackbar.
    if(!press&&!drag)return false;
    const auto notify=[&](int code){
        const int position=code==TB_THUMBTRACK?static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0)):0;
        SendMessageW(GetParent(control),WM_HSCROLL,MAKEWPARAM(code,position),reinterpret_cast<LPARAM>(control));
    };
    RECT area{};
    GetClientRect(control,&area);
    const auto track=sliderTrack(area,p(10),p(7));
    const int low=static_cast<int>(SendMessageW(control,TBM_GETRANGEMIN,0,0));
    const int high=static_cast<int>(SendMessageW(control,TBM_GETRANGEMAX,0,0));
    const int position=static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));
    const auto follow=[&]{
        const int next=sliderPositionAt(track.left,track.right,low,high,GET_X_LPARAM(l)-sliderDrag.offset);
        if(next==position)return;
        SendMessageW(control,TBM_SETPOS,TRUE,next);
        notify(TB_THUMBTRACK);
    };
    switch(msg){
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        if(!IsWindowEnabled(control))return true;
        SetFocus(control);
        SetCapture(control);
        if(GetCapture()!=control)return true;
        sliderDrag={control,sliderGrabOffset(GET_X_LPARAM(l),
            sliderKnobX(track.left,track.right,low,high,position),p(14))};
        follow();
        return true;
    case WM_MOUSEMOVE:
        follow();
        return true;
    case WM_LBUTTONUP:
        follow();
        ReleaseCapture();
        return true;
    case WM_CANCELMODE:
        ReleaseCapture();
        return true;
    case WM_CAPTURECHANGED:
        // Also reached when another window takes the mouse; the value shown is the one that is kept.
        sliderDrag={};
        notify(TB_ENDTRACK);
        return true;
    }
    return false;
}

LRESULT CALLBACK App::sliderSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    const bool mediaTrack=app.panel==Panel::media&&hwnd==app.slider;
    const bool settings=GetParent(hwnd)==app.settingsBody.window;
    auto& motion=app.settingsSliderSlide;
    const bool stepped=settings&&(msg==WM_MOUSEWHEEL||msg==WM_KEYDOWN)&&GetCapture()!=hwnd;
    if(msg==WM_GETOBJECT)if(const auto answer=answerSlider(hwnd,w,l))return *answer;
    const auto position=[&]{return static_cast<int>(SendMessageW(hwnd,TBM_GETPOS,0,0));};
    const int before=stepped?position():0;
    if(motion.window==hwnd&&(msg==WM_NCDESTROY||msg==TBM_SETPOS||msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK)){
        KillTimer(app.bar,settingsSliderTimer);
        motion={};
    }
    if(msg==WM_ERASEBKGND)return 1;
    const bool centerSlider=GetParent(hwnd)==app.dropdown&&GetPropW(hwnd,ui::surfaceWheelControl);
    if(centerSlider){
        if(msg==WM_PAINT){
            PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
            app.paintControlSlider(hwnd,dc);
            EndPaint(hwnd,&ps);return 0;
        }
        if(app.controlSliderInput(hwnd,msg,w,l))return 0;
    }
    if(msg==WM_PAINT){
        PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);RECT area{};GetClientRect(hwnd,&area);
        const auto& c=app.palette();
        const auto parent=GetParent(hwnd);
        const bool onCard=settings||(parent&&parent==app.debugComponents); // The samples show the slider of the settings.
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            ui::fill(output,area,onCard?c.card:
                parent==app.dropdown&&app.dropdownGlass?app.paintKey:c.base);
            const auto min=SendMessageW(hwnd,TBM_GETRANGEMIN,0,0),max=SendMessageW(hwnd,TBM_GETRANGEMAX,0,0);
            const auto at=motion.window==hwnd&&motion.start?
                ui::segmentPosition(motion.from,motion.to,app.motionSince(motion.start)):static_cast<double>(position());
            const auto value=static_cast<int>(std::lround(100*(at-min)/std::max<LRESULT>(1,max-min)));
            const auto track=sliderTrack(area,app.p(10),app.p(mediaTrack?5:7));
            if(onCard)app.drawSettingsSlider(output,area,track,(at-min)/std::max<LRESULT>(1,max-min),IsWindowEnabled(hwnd)!=FALSE);
            else ui::progress(output,track,value,c,IsWindowEnabled(hwnd));
            if(GetFocus()==hwnd&&!(SendMessageW(hwnd,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS))
                ui::card(output,{2,2,area.right-2,area.bottom-2},app.p(8),CLR_INVALID,c.focus);
        });
        EndPaint(hwnd,&ps);return 0;
    }
    if(msg==WM_NCDESTROY){
        if(app.sliderDrag.window==hwnd)app.sliderDrag={};
        nameControl(hwnd,{});
        RemoveWindowSubclass(hwnd,sliderSkin,key);
        return DefSubclassProc(hwnd,msg,w,l);
    }
    if(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK)
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
    if(mediaTrack){
        const auto moveThumb=[&]{
            RECT area{};
            GetClientRect(hwnd,&area);
            const auto track=sliderTrack(area,app.p(10),app.p(5));
            if(width(track)<=0)return;
            const int x=std::clamp<LONG>(GET_X_LPARAM(l),track.left,track.right);
            const int value=MulDiv(x-track.left,mediaSliderMax,width(track));
            const auto target=app.mediaSeekTarget(value);
            SendMessageW(hwnd,TBM_SETPOS,TRUE,mediaSliderValue(target,app.snapshot.media.length));
            app.updateMediaProgress();
        };
        if(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK){
            if(IsWindowEnabled(hwnd)){
                SetFocus(hwnd);
                SetCapture(hwnd);
                if(GetCapture()==hwnd)moveThumb();
            }
            return 0;
        }
        if((msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP)&&GetCapture()==hwnd){
            moveThumb();
            if(msg==WM_LBUTTONUP){
                app.commitMediaSeek();
                ReleaseCapture();
            }
            return 0;
        }
        if(msg==WM_CANCELMODE&&GetCapture()==hwnd)ReleaseCapture();
    }else if(!centerSlider&&app.sliderDragInput(hwnd,msg,l))return 0;
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(stepped&&IsWindow(hwnd)&&app.animationsEnabled()){
        const int after=position();
        if(before!=after){
            const auto now=ticks();
            const auto previous=motion.window;
            const auto from=previous==hwnd?
                ui::segmentPosition(motion.from,motion.to,now-motion.start):static_cast<double>(before);
            const auto interval=std::max(8u,1000u/std::max(60u,app.displayHz));
            if(previous&&previous!=hwnd)InvalidateRect(previous,nullptr,FALSE);
            motion=SetTimer(app.bar,settingsSliderTimer,interval,nullptr)?
                SettingsSliderSlide{hwnd,from,after,now}:SettingsSliderSlide{};
        }
    }
    // The native trackbar invalidates its own thumb bounds, which differ from the custom drawing.
    if(msg==TBM_SETPOS||msg==WM_LBUTTONDOWN||(msg==WM_MOUSEMOVE&&(w&MK_LBUTTON))||msg==WM_LBUTTONUP||
       msg==WM_MOUSEWHEEL||msg==WM_KEYDOWN||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||
       msg==WM_UPDATEUISTATE||msg==WM_ENABLE)
        InvalidateRect(hwnd,nullptr,FALSE);
    return result;
}

LRESULT CALLBACK App::scrollSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_MOUSEWHEEL){
        // Two rows a notch. Touchpads send fractions of one, so what does not make a row is kept in the context.
        constexpr int rowDelta=WHEEL_DELTA/2;
        const int delta=static_cast<int>(static_cast<INT_PTR>(context))+GET_WHEEL_DELTA_WPARAM(w);
        SetWindowSubclass(hwnd,scrollSkin,key,static_cast<DWORD_PTR>(static_cast<INT_PTR>(delta%rowDelta)));
        const auto current=SendMessageW(hwnd,LB_GETTOPINDEX,0,0);
        const auto count=SendMessageW(hwnd,LB_GETCOUNT,0,0);
        if(count>0){
            const auto next=std::clamp<LRESULT>(current-delta/rowDelta,0,count-1);
            SendMessageW(hwnd,LB_SETTOPINDEX,next,0);
        }
        return 0;
    }
    if(msg==WM_NCDESTROY){nameControl(hwnd,{});RemoveWindowSubclass(hwnd,scrollSkin,key);}
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(msg==LB_ADDSTRING||msg==LB_RESETCONTENT||msg==WM_SIZE)ShowScrollBar(hwnd,SB_VERT,FALSE);
    return result;
}

void App::hideTip(Tooltip& tip) {
    if(tip.window&&IsWindowVisible(tip.window))ShowWindow(tip.window,SW_HIDE);
    tip.surface.hide();
}

void App::syncTip(Tooltip& tip) {
    if(!tip.window||!IsWindowVisible(tip.window))return;
    tip.glass=SetLayeredWindowAttributes(tip.window,paintKey,0,LWA_COLORKEY)&&
        tip.surface.sync(tip.window,p(ui::rowRadius),p(7),materialFor(true));
    if(!tip.glass)tip.surface.hide();
    InvalidateRect(tip.window,nullptr,FALSE);
}

void App::placeTip(Tooltip& tip,int centerX,int y,int maxWidth) {
    const int margin=p(9);
    const int textWidth=std::max(ui::textWidth(tip.lines[0],smallFont),ui::textWidth(tip.lines[1],smallFont));
    const int w=std::min({maxWidth,width(screen.rcMonitor)-2*margin,
        std::clamp(textWidth+p(24),p(56),p(290))});
    if(tip.lines[0].empty()||w<=0)return;
    if(!tip.window){
        tip.window=window(tipClass,L"",WS_POPUP,WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST|WS_EX_TRANSPARENT|WS_EX_LAYERED);
        if(!tip.window)return;
    }
    const int h=p(tooltipHeight+(tip.lines[1].empty()?0:19));
    const int x=std::clamp(centerX-w/2,static_cast<int>(screen.rcMonitor.left)+margin,
        static_cast<int>(screen.rcMonitor.right)-w-margin);
    RECT old{},next{x,y,x+w,y+h};
    if(IsWindowVisible(tip.window)&&GetWindowRect(tip.window,&old)&&EqualRect(&old,&next)){
        InvalidateRect(tip.window,nullptr,FALSE);
        return;
    }
    crop(tip.window,w,h,p(ui::rowRadius));
    SetWindowPos(tip.window,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    syncTip(tip);
}

void App::ButtonPaint::centered(Glyph glyph,int size,COLORREF color) const {
    ui::icon(dc,glyph,symbolAt((width(rect)-size)/2,(height(rect)-size)/2,size),color);
}

void App::drawButton(const DRAWITEMSTRUCT& item,HWND parent) {
    if (preview && parent == preview) {
        drawPreviewButton(item);
        return;
    }
    if(parent==dropdown&&drawControlCenterButton(item))return;
    const auto& c=palette();
    auto r=item.rcItem;
    auto dc=item.hDC;
    const auto id=static_cast<int>(item.CtlID);
    const auto ownParent=GetParent(item.hwndItem);
    const bool onBar=parent==bar,onDropdown=parent==dropdown,onDock=parent==dock,onTool=parent==tool;
    const bool onSettingsBody=onTool&&ownParent==settingsBody.window;
    const bool isNav=onTool&&id>=nav&&id<nav+static_cast<int>(pages.size());
    const bool selected=isNav&&id==nav+page;
    const bool isHover=onDock?id-dockId==dockUi.hovered:
        tracksButtonHover(item.hwndItem)&&GetPropW(item.hwndItem,buttonHover)!=nullptr;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
        !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    const auto tint=disabled?c.quiet:c.text;
    const bool sample=onSettingsBody&&page==1&&(id==setting+6||id==setting+7);
    const auto background=onSettingsBody&&!sample?c.card:
        (onBar&&barGlass)||(onDropdown&&dropdownGlass)||(onDock&&dockGlass)?paintKey:isNav?settingsPanel():
        onTool&&toolType==Tool::settings?settingsGround():c.base;
    const auto caption=windowText(item.hwndItem);
    if(drawTrayButton(item,parent,background,focused,pressed,isHover))return;
    if(onTool&&toolType!=Tool::settings)paintLauncherUnder(dc,item.hwndItem,r);
    else ui::fill(dc,r,background);
    if (onBar && id == imeIndicatorId) {
        ui::label(dc, caption, r, font, c.quiet, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        return;
    }
    RECT cardBox=r;
    const int edge=GetParent(item.hwndItem)==tool&&toolType!=Tool::settings?lp(2):p(2);
    InflateRect(&cardBox,-edge,-edge);
    const ButtonPaint paint{c,dc,item.hwndItem,r,cardBox,caption,id,tint,isHover,pressed,focused,disabled};
    if(onDropdown&&panel==Panel::weather){drawWeatherButton(paint);return;}
    if(onDock){drawDockButton(paint);return;}
    if(onBar&&id>=1&&id<=9){drawBarButton(paint);return;}
    if(onBar&&id==debugButtonId){drawDebugButton(paint);return;}
    if(onBar&&id>=pluginButtonBase&&id<pluginButtonBase+pluginBarSlots){drawPluginButton(paint);return;}
    if(onTool&&id>=setting+100&&id<setting+106&&page==4){drawGalleryButton(paint);return;}
    if(sample){drawMaterialChoice(paint);return;}
    if(onSettingsBody&&GetPropW(item.hwndItem,L"DesktopExtension.SettingToggle")){
        drawSettingToggle(paint);
        return;
    }
    if(onTool&&drawToolChromeButton(paint))return;
    if(isNav){drawSettingsNavButton(paint,selected);return;}
    if(onSettingsBody){drawSettingsBodyButton(paint);return;}
    if(onDropdown&&id>=detail&&drawPanelButton(paint))return;
    const auto outline=onDropdown?chipEdge():c.line;
    ui::card(dc,cardBox,p(ui::rowRadius),onDropdown?chipColor(isHover||pressed):isHover||pressed||selected?c.hover:c.card,focused?c.focus:outline);
    r.left+=p(8);r.right-=p(8);
    ui::label(dc,caption,r,font,tint,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}
} // namespace dx
