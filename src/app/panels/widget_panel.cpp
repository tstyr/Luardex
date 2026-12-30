// The panel beside the arranging bar: how the selected widget looks. A built-in one shows a sample of each of its
// sizes, drawn as the widget itself is. A choice is one step that the bar can undo, and is kept or cancelled with it.

#include "app/app.h"
#include "plugins/widget_place.h"

namespace dx {
namespace {
constexpr wchar_t lookPanelClass[]=L"DesktopExtension.WidgetPanel";
constexpr int styleFirst=20,sizeFirst=30;
constexpr int panelWide=344,panelHigh=458,panelPad=16; // DIP, as below.
constexpr int styleTop=68,styleHigh=32,sampleTop=134,sampleWide=152,sampleHigh=150,sampleGap=8,sampleCaption=26;
constexpr int sampleScale=36; // Percent.
constexpr std::array styleNames{L"ダーク",L"ライト",L"アクセント",L"透過"};
constexpr std::array sizeNames{L"標準",L"小",L"中",L"大"};
}

void App::toggleWidgetPanel() {
    if(!widgetToolbar)return;
    if(widgetPanel){DestroyWindow(widgetPanel);return;}
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};
        type.hInstance=instance();
        type.lpszClassName=lookPanelClass;
        type.lpfnWndProc=widgetPanelProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"Widget panel class unavailable");return;}
        classReady=true;
    }
    // Owned by the bar: it stays above it and goes with it.
    widgetPanel=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,lookPanelClass,uiText(L"ウィジェットの見た目").c_str(),
        WS_POPUP|WS_CLIPCHILDREN,0,0,0,0,widgetToolbar,nullptr,instance(),this);
    if(!widgetPanel){log(L"Widget panel could not be created");return;}
    const auto add=[&](const wchar_t* name,int id,bool first){
        const auto control=button(widgetPanel,uiText(name).c_str(),id,0,0,0);
        if(control&&first)SetWindowLongPtrW(control,GWL_STYLE,GetWindowLongPtrW(control,GWL_STYLE)|WS_GROUP);
    };
    for(size_t i=0;i<styleNames.size();++i)add(styleNames[i],styleFirst+static_cast<int>(i),!i);
    for(size_t i=0;i<sizeNames.size();++i)add(sizeNames[i],sizeFirst+static_cast<int>(i),!i);
    layoutWidgetPanel();
    updateWidgetPanel();
    ShowWindow(widgetPanel,SW_SHOW);
    SetForegroundWindow(widgetPanel);
    const auto first=GetDlgItem(widgetPanel,styleFirst);
    SetFocus(first&&IsWindowVisible(first)?first:widgetPanel);
}

// Beside the work area's edge that is farther from the selected widget. It stays where the user drags it.
void App::layoutWidgetPanel() {
    if(!widgetPanel)return;
    const int wide=p(panelWide),high=p(panelHigh);
    RECT now{};GetWindowRect(widgetPanel,&now);
    RECT box{now.left,now.top,now.left+wide,now.top+high};
    if(width(now)!=wide||height(now)!=high){
        const RECT& work=screen.rcWork;
        RECT area{};
        const auto* widget=selectedWidget();
        const bool onLeft=widget&&widget->window&&GetWindowRect(widget->window,&area)&&
            area.left+area.right<work.left+work.right;
        box.left=onLeft?work.right-wide-p(24):work.left+p(24);
        box.top=work.top+std::max(0,(static_cast<int>(height(work))-high)/3);
        box.right=box.left+wide;box.bottom=box.top+high;
    }
    MONITORINFO info{sizeof(info)};
    if(GetMonitorInfoW(MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST),&info))box=keepWidgetWithin(info.rcWork,box);
    SetWindowPos(widgetPanel,nullptr,box.left,box.top,wide,high,SWP_NOZORDER|SWP_NOACTIVATE);
    crop(widgetPanel,wide,high,p(ui::cardRadius));
    const auto place=[&](int id,int x,int y,int w,int h){
        const auto control=GetDlgItem(widgetPanel,id);
        if(!control)return;
        SetWindowPos(control,nullptr,p(x),p(y),p(w),p(h),SWP_NOZORDER|SWP_NOACTIVATE);
        SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    };
    constexpr int count=static_cast<int>(styleNames.size()),each=(panelWide-2*panelPad+4)/count;
    for(int i=0;i<count;++i)place(styleFirst+i,panelPad+i*each,styleTop,each-4,styleHigh);
    for(int i=0;i<static_cast<int>(sizeNames.size());++i)
        place(sizeFirst+i,panelPad+i%2*(sampleWide+sampleGap),sampleTop+i/2*(sampleHigh+sampleGap),sampleWide,sampleHigh);
}

void App::updateWidgetPanel() {
    if(!widgetPanel)return;
    auto* widget=selectedWidget();
    const auto* draft=widget&&widget->builtIn()?draftOf(*widget):nullptr;
    const auto show=[&](int id,bool chosen){
        const auto control=GetDlgItem(widgetPanel,id);
        if(!control)return;
        if(chosen)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        else RemovePropW(control,L"DesktopExtension.SettingSelected");
        ShowWindow(control,draft?SW_SHOWNA:SW_HIDE);
    };
    for(size_t i=0;i<styleNames.size();++i)show(styleFirst+static_cast<int>(i),draft&&static_cast<size_t>(draft->look())==i);
    for(size_t i=0;i<sizeNames.size();++i)show(sizeFirst+static_cast<int>(i),draft&&static_cast<size_t>(draft->sized())==i);
    RedrawWindow(widgetPanel,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}

// The keys of the panel itself. The arrows go from button to button here; the widget is moved from the bar.
bool App::widgetPanelKey(const MSG& msg) {
    if(!widgetPanel||msg.message!=WM_KEYDOWN||(msg.hwnd!=widgetPanel&&!IsChild(widgetPanel,msg.hwnd)))return false;
    if(msg.wParam==VK_ESCAPE){
        toggleWidgetPanel(); // Only this closes: the arranging goes on.
        SetForegroundWindow(widgetToolbar);
        SetFocus(GetDlgItem(widgetToolbar,1));
        return true;
    }
    if(msg.wParam==VK_RETURN){
        if(!(HIWORD(msg.lParam)&KF_REPEAT)&&msg.hwnd!=widgetPanel)SendMessageW(msg.hwnd,BM_CLICK,0,0);
        return true;
    }
    if((msg.wParam=='Z'||msg.wParam=='Y')&&GetKeyState(VK_CONTROL)<0&&GetKeyState(VK_MENU)>=0){
        stepWidgetHistory(msg.wParam=='Y'||GetKeyState(VK_SHIFT)<0);
        return true;
    }
    if(msg.wParam==VK_F6&&!deskWidgets.empty()){
        endWidgetDrags();
        widgetHistory.endRun();
        selectWidget((widgetSelected+1)%deskWidgets.size());
        return true;
    }
    return false;
}

// The widget as it would be, small, on a piece of something like a wallpaper.
void App::drawWidgetSample(HDC dc,const RECT& area,const WidgetDraft& draft) {
    const UINT tiny=static_cast<UINT>(std::max(1,MulDiv(static_cast<int>(scaledDpi(dpi,cfg.uiScale)),sampleScale,100)));
    const SIZE size=builtInWidgetSize(draft.kind,draft.sized(),tiny);
    const auto picture=drawWidget({draft.kind,tiny,draft.look(),shellFace(),draft.sized(),
        draft.look()==WidgetLook::accent?widgetAccent():COLORREF{}},size,
        widgetContent(draft.kind,draft.sized(),builtInContent(draft.kind,draft.sized())));
    if(!picture){log(L"Widget sample could not be drawn");return;}
    const int left=area.left+(static_cast<int>(width(area))-size.cx)/2,top=area.top+(static_cast<int>(height(area))-size.cy)/2;
    if(!AlphaBlend(dc,left,top,size.cx,size.cy,picture->dc,0,0,size.cx,size.cy,{AC_SRC_OVER,0,255,AC_SRC_ALPHA}))
        log(L"Widget sample could not be shown");
}

void App::drawWidgetPanelButton(const DRAWITEMSTRUCT& item) {
    const auto c=palette();
    const auto control=item.hwndItem;
    const int id=static_cast<int>(item.CtlID);
    const bool chosen=GetPropW(control,L"DesktopExtension.SettingSelected")!=nullptr;
    const bool hover=GetPropW(control,buttonHover)!=nullptr||(item.itemState&ODS_SELECTED);
    const bool focused=(item.itemState&ODS_FOCUS)&&!(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    bufferedPaint(item.hDC,item.rcItem,[&](HDC dc){
        RECT box=item.rcItem;
        ui::fill(dc,box,c.base);
        InflateRect(&box,-p(1),-p(1));
        ui::card(dc,box,p(ui::rowRadius),hover?c.hover:c.card,focused?c.focus:chosen?c.accent:c.line);
        if(focused||chosen){
            InflateRect(&box,-1,-1);
            ui::card(dc,box,p(ui::rowRadius)-1,CLR_INVALID,chosen?c.accent:c.focus);
        }
        RECT text=item.rcItem;
        if(id>=sizeFirst&&id<sizeFirst+static_cast<int>(sizeNames.size())){
            text.top=text.bottom-p(sampleCaption);
            RECT backdrop{item.rcItem.left+p(5),item.rcItem.top+p(5),item.rcItem.right-p(5),text.top};
            const auto accent=widgetAccent();
            ui::shadedCard(dc,backdrop,p(ui::rowRadius)-p(3),ui::mix(accent,RGB(150,170,200),.6),ui::mix(accent,RGB(60,80,120),.6));
            auto* widget=selectedWidget();
            if(const auto* draft=widget&&widget->builtIn()?draftOf(*widget):nullptr){
                auto shown=*draft;
                shown.size=widgetSizeNames[static_cast<size_t>(id-sizeFirst)];
                drawWidgetSample(dc,backdrop,shown);
            }
        }
        ui::label(dc,windowText(control),text,id<sizeFirst?font:smallFont,chosen?c.accent:c.text,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
    });
}

LRESULT CALLBACK App::widgetPanelProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!self)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_NCDESTROY:
        if(self->widgetPanel==hwnd)self->widgetPanel=nullptr;
        break;
    case WM_CLOSE:DestroyWindow(hwnd);return 0;
    case WM_COMMAND:{
        const int id=LOWORD(w);
        if(HIWORD(w)!=BN_CLICKED)break;
        const auto* widget=self->selectedWidget();
        if(!widget||!widget->builtIn())return 0;
        if(id>=styleFirst&&id<styleFirst+static_cast<int>(styleNames.size()))self->changeWidgetDraft([&](WidgetDraft& draft){
            const auto look=static_cast<WidgetLook>(id-styleFirst);
            if(look!=draft.look())draft.style=widgetStyleNames[static_cast<size_t>(look)]; // A name not known here is kept.
        });
        else if(id>=sizeFirst&&id<sizeFirst+static_cast<int>(sizeNames.size()))
            self->changeWidgetDraft([&](WidgetDraft& draft){self->sizeBuiltInDraft(draft,static_cast<WidgetSize>(id-sizeFirst));});
        return 0;
    }
    case WM_NCHITTEST:return HTCAPTION; // Dragged out of the way by its background.
    case WM_DRAWITEM:self->drawWidgetPanelButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(l));return TRUE;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            const auto c=self->palette();
            const auto line=[&](std::wstring_view text,int top,int high,HFONT face,COLORREF color,UINT more=DT_SINGLELINE|DT_VCENTER){
                ui::label(out,text,{self->p(panelPad),self->p(top),client.right-self->p(panelPad),self->p(top+high)},face,color,
                    more|DT_NOPREFIX|DT_END_ELLIPSIS);
            };
            ui::fill(out,client,c.base);
            ui::card(out,client,self->p(ui::cardRadius),CLR_INVALID,c.line);
            const auto* widget=self->selectedWidget();
            line(widget?widget->name:std::wstring{},14,26,self->bold,c.text);
            if(widget&&widget->builtIn()){
                line(self->uiText(L"スタイル"),46,20,self->smallFont,c.quiet);
                line(self->uiText(L"大きさ"),112,20,self->smallFont,c.quiet);
            }else if(widget)line(self->uiText(L"このウィジェットの大きさは、右下の印をドラッグして変えられます。"),50,60,self->font,c.quiet,DT_WORDBREAK);
        });
        EndPaint(hwnd,&ps);return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
