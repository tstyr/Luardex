// Arranging the plugin widgets on screen: they come above the windows, are dragged to move and by their lower
// right corner to resize, on a grid, and a small bar keeps or cancels the result. Nothing reaches the plugins
// while arranging.
#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/widget_place.h"
#include <windowsx.h>

namespace dx {
namespace {
constexpr wchar_t toolbarClass[]=L"DesktopExtension.WidgetToolbar";
constexpr int arrangeKeep=1,arrangeCancel=2,arrangeReset=3;
constexpr int cornerSize=24,toolbarWide=420,toolbarHigh=96; // DIP.
}

// The entry being arranged, taken from the settings on first use.
PluginWidgetPlacement* App::draftOf(const DeskWidget& widget) {
    const auto same=[&](const PluginWidgetPlacement& each){
        return each.plugin==widget.plugin&&each.widget==widget.widget;
    };
    const auto found=std::find_if(widgetDraft.begin(),widgetDraft.end(),same);
    if(found!=widgetDraft.end())return &*found;
    const auto kept=std::find_if(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),same);
    if(kept==cfg.pluginWidgets.end())return nullptr;
    widgetDraft.push_back(*kept);
    return &widgetDraft.back();
}

const PluginWidgetPlacement& App::shownPlacement(const PluginWidgetPlacement& placed) const {
    if(widgetToolbar)
        for(const auto& each:widgetDraft)if(each.plugin==placed.plugin&&each.widget==placed.widget)return each;
    return placed;
}

void App::startWidgetArrange() {
    if(widgetToolbar||safe||full||deskWidgets.empty())return;
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};
        type.hInstance=instance();
        type.lpszClassName=toolbarClass;
        type.lpfnWndProc=widgetToolbarProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"Widget toolbar class unavailable");return;}
        classReady=true;
    }
    closeTool(); // The settings window would cover what is being arranged.
    const int wide=p(toolbarWide),high=p(toolbarHigh);
    const RECT& work=screen.rcWork;
    widgetToolbar=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,toolbarClass,L"ウィジェットの配置",WS_POPUP,
        work.left+(static_cast<int>(width(work))-wide)/2,work.bottom-high-p(120),wide,high,nullptr,nullptr,instance(),this);
    if(!widgetToolbar){log(L"Widget toolbar could not be created");return;}
    crop(widgetToolbar,wide,high,p(14));
    const std::pair<const wchar_t*,int> buttons[]{{L"確定",arrangeKeep},{L"キャンセル",arrangeCancel},
        {L"既定に戻す",arrangeReset}};
    const int each=(toolbarWide-32)/3;
    int x=16;
    for(const auto& [caption,id]:buttons){
        const auto handle=button(widgetToolbar,caption,id,x,50,each-8);
        if(handle)SendMessageW(handle,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        x+=each;
    }
    widgetDraft=cfg.pluginWidgets;
    widgetSelected=0;
    for(const auto& widget:deskWidgets){
        if(!widget->window)continue;
        widget->hover.clear();widget->pressed.clear();
        SetWindowLongPtrW(widget->window,GWL_EXSTYLE,
            GetWindowLongPtrW(widget->window,GWL_EXSTYLE)&~static_cast<LONG_PTR>(WS_EX_TRANSPARENT));
        SetWindowPos(widget->window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        InvalidateRect(widget->window,nullptr,FALSE);
    }
    ShowWindow(widgetToolbar,SW_SHOW);
    SetForegroundWindow(widgetToolbar);
    SetFocus(GetDlgItem(widgetToolbar,arrangeKeep));
}

void App::finishWidgetArrange(bool keep) {
    if(!widgetToolbar)return;
    const HWND toolbar=std::exchange(widgetToolbar,nullptr);
    DestroyWindow(toolbar);
    if(keep){
        // Only the places: whether a widget is there, shown, and its settings are not arranged here.
        for(auto& placed:cfg.pluginWidgets)
            for(const auto& draft:widgetDraft)if(draft.plugin==placed.plugin&&draft.widget==placed.widget){
                placed.monitor=draft.monitor;placed.x=draft.x;placed.y=draft.y;
                placed.width=draft.width;placed.height=draft.height;
            }
        dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
    }
    widgetDraft.clear();
    for(const auto& widget:deskWidgets){
        if(!widget->window)continue;
        widget->moving=widget->sizing=false;
        if(GetCapture()==widget->window)ReleaseCapture();
        SetWindowPos(widget->window,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        InvalidateRect(widget->window,nullptr,FALSE);
    }
    syncDeskWidgets(); // Back behind the windows, at the kept places.
}

POINT App::defaultWidgetSpot(SIZE size,const std::vector<PluginWidgetPlacement>& others) const {
    const int scale=std::max(1,p(96));
    const SIZE work{MulDiv(static_cast<int>(width(screen.rcWork)),96,scale),
        MulDiv(static_cast<int>(height(screen.rcWork)),96,scale)};
    std::vector<RECT> taken;
    for(const auto& each:others)
        if(each.monitor.empty())taken.push_back({each.x,each.y,each.x+each.width,each.y+each.height});
    const auto keepOff=[&](const RECT& box){ // On screen; taken in DIP of the work area.
        const auto dip=[&](LONG pixels){return MulDiv(static_cast<int>(pixels),96,scale);};
        taken.push_back({dip(box.left-screen.rcWork.left),dip(box.top-screen.rcWork.top),
            dip(box.right-screen.rcWork.left),dip(box.bottom-screen.rcWork.top)});
    };
    if(const auto built=widgets.area())keepOff(*built); // The built-in widgets.
    // The bar covers the top of the work area unless it reserves it.
    if(RECT box{};bar&&GetWindowRect(bar,&box))keepOff(box);
    return freeWidgetSpot(work,size,taken);
}

// Every widget on screen goes back to its declared size, down from the top right.
void App::resetWidgetPlaces() {
    if(!deskPlugins)return;
    std::vector<PluginWidgetPlacement> placedSoFar;
    for(const auto& widget:deskWidgets){
        auto* placed=draftOf(*widget);
        if(!placed)continue;
        for(const auto& found:*deskPlugins)
            if(found.manifest&&found.manifest->id==placed->plugin)if(const auto* declared=found.manifest->widget(placed->widget)){
                placed->width=declared->width;placed->height=declared->height;
            }
        const POINT spot=defaultWidgetSpot({placed->width,placed->height},placedSoFar);
        placed->monitor.clear();placed->x=spot.x;placed->y=spot.y;
        placedSoFar.push_back(*placed);
        if(!widget->window)continue;
        placeDeskWidget(*widget,*placed,GetWindow(widget->window,GW_OWNER));
        InvalidateRect(widget->window,nullptr,FALSE);
    }
}

// Puts a widget where box is on screen, snapped to the grid. A move picks the display most of the box is on;
// a resize stays on the widget's own.
void App::moveDeskWidget(DeskWidget& widget,RECT box,bool sizing) {
    auto* placed=draftOf(widget);
    if(!placed||!widget.window)return;
    const PluginWidgetPlacement before=*placed;
    if(!sizing){
        // No path stands for the bar's display, as in placeDeskWidget().
        const HMONITOR target=MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST);
        placed->monitor=target==MonitorFromRect(&screen.rcMonitor,MONITOR_DEFAULTTONEAREST)?
            std::wstring{}:displayDevicePath(target);
    }
    const RECT area=widgetWork(placed->monitor,screen.rcWork);
    const int scale=std::max(1,p(96));
    const auto dip=[&](LONG pixels){return static_cast<LONG>(MulDiv(static_cast<int>(pixels),96,scale));};
    const SIZE work{dip(static_cast<LONG>(width(area))),dip(static_cast<LONG>(height(area)))};
    if(sizing){
        // The upper left corner stays; only the size follows the pointer.
        const SIZE size=snapWidgetSize({dip(static_cast<LONG>(width(box))),dip(static_cast<LONG>(height(box)))},
            {work.cx-placed->x,work.cy-placed->y});
        placed->width=size.cx;placed->height=size.cy;
    }else{
        const POINT spot=snapWidgetSpot(work,{placed->width,placed->height},
            {dip(box.left-area.left),dip(box.top-area.top)});
        placed->x=spot.x;placed->y=spot.y;
    }
    if(placed->monitor==before.monitor&&placed->x==before.x&&placed->y==before.y&&
        placed->width==before.width&&placed->height==before.height)return;
    placeDeskWidget(widget,*placed,GetWindow(widget.window,GW_OWNER));
    InvalidateRect(widget.window,nullptr,FALSE);
}

LRESULT App::arrangeDeskWidget(DeskWidget& widget,HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    const POINT at{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    const auto onCorner=[&](POINT point){
        RECT client{};GetClientRect(hwnd,&client);
        return point.x>=client.right-p(cornerSize)&&point.y>=client.bottom-p(cornerSize);
    };
    switch(msg){
    case WM_SETCURSOR:{
        POINT cursor{};GetCursorPos(&cursor);ScreenToClient(hwnd,&cursor);
        SetCursor(LoadCursorW(nullptr,widget.sizing||(!widget.moving&&onCorner(cursor))?IDC_SIZENWSE:IDC_SIZEALL));
        return TRUE;
    }
    case WM_LBUTTONDOWN:{
        for(size_t i=0;i<deskWidgets.size();++i){
            if(deskWidgets[i].get()==&widget)widgetSelected=i;
            if(deskWidgets[i]->window)InvalidateRect(deskWidgets[i]->window,nullptr,FALSE);
        }
        GetCursorPos(&widget.dragFrom);
        GetWindowRect(hwnd,&widget.dragBox);
        widget.sizing=onCorner(at);
        widget.moving=!widget.sizing;
        SetForegroundWindow(widgetToolbar); // The keys keep working, and the drag is followed everywhere.
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE:{
        if(!widget.moving&&!widget.sizing)return 0;
        POINT cursor{};GetCursorPos(&cursor);
        const LONG dx=cursor.x-widget.dragFrom.x,dy=cursor.y-widget.dragFrom.y;
        RECT box=widget.dragBox;
        if(widget.sizing){box.right+=dx;box.bottom+=dy;}
        else OffsetRect(&box,dx,dy);
        moveDeskWidget(widget,box,widget.sizing);
        return 0;
    }
    case WM_LBUTTONUP:
        widget.moving=widget.sizing=false;
        if(GetCapture()==hwnd)ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        widget.moving=widget.sizing=false;
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

void App::paintArrangeMarks(const DeskWidget& widget,HDC dc,const RECT& client) const {
    const auto c=palette();
    const bool selected=widgetSelected<deskWidgets.size()&&deskWidgets[widgetSelected].get()==&widget;
    RECT ring=client;
    // One-pixel rings drawn inwards, the radius shrinking with them so that the corners stay filled.
    for(int i=0;i<(selected?p(3):p(1));++i){
        ui::card(dc,ring,p(18)-i,CLR_INVALID,c.accent);
        InflateRect(&ring,-1,-1);
    }
    const RECT corner{client.right-p(18),client.bottom-p(18),client.right-p(8),client.bottom-p(8)};
    ui::card(dc,corner,p(3),c.accent);
}

// Esc cancels and Enter keeps; the arrows move the selected widget a step, with Shift they resize it, and F6
// picks the next one.
bool App::widgetArrangeKey(const MSG& msg) {
    if(!widgetToolbar||msg.message!=WM_KEYDOWN||(msg.hwnd!=widgetToolbar&&!IsChild(widgetToolbar,msg.hwnd)))
        return false;
    if(msg.wParam==VK_ESCAPE){finishWidgetArrange(false);return true;}
    if(msg.wParam==VK_RETURN){
        const int id=GetDlgCtrlID(GetFocus());
        SendMessageW(widgetToolbar,WM_COMMAND,MAKEWPARAM(id==arrangeCancel||id==arrangeReset?id:arrangeKeep,BN_CLICKED),0);
        return true;
    }
    if(deskWidgets.empty())return false;
    if(msg.wParam==VK_F6){
        widgetSelected=(widgetSelected+1)%deskWidgets.size();
        for(const auto& widget:deskWidgets)if(widget->window)InvalidateRect(widget->window,nullptr,FALSE);
        return true;
    }
    const LONG x=msg.wParam==VK_LEFT?-1:msg.wParam==VK_RIGHT?1:0,y=msg.wParam==VK_UP?-1:msg.wParam==VK_DOWN?1:0;
    if(!x&&!y)return false;
    auto& widget=*deskWidgets[std::min(widgetSelected,deskWidgets.size()-1)];
    if(!widget.window)return true;
    RECT box{};GetWindowRect(widget.window,&box);
    const bool sizing=GetKeyState(VK_SHIFT)<0;
    if(sizing){box.right+=x*p(widgetGrid);box.bottom+=y*p(widgetGrid);}
    else OffsetRect(&box,x*p(widgetGrid),y*p(widgetGrid));
    moveDeskWidget(widget,box,sizing);
    return true;
}

LRESULT CALLBACK App::widgetToolbarProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!self)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_COMMAND:
        if(HIWORD(w)!=BN_CLICKED)break;
        if(LOWORD(w)==arrangeKeep)self->finishWidgetArrange(true);
        else if(LOWORD(w)==arrangeCancel)self->finishWidgetArrange(false);
        else if(LOWORD(w)==arrangeReset)self->resetWidgetPlaces();
        return 0;
    case WM_CLOSE:self->finishWidgetArrange(false);return 0;
    case WM_NCHITTEST:return HTCAPTION; // Dragged out of the way by its background.
    case WM_DRAWITEM:{
        const auto& item=*reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        self->drawButton(item,hwnd);
        return TRUE;
    }
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){
            const auto c=self->palette();
            ui::fill(out,client,c.base);
            ui::card(out,client,self->p(14),CLR_INVALID,c.line);
            ui::label(out,L"ドラッグで移動、右下の角で大きさを変更。Esc で元に戻します。",
                {self->p(16),self->p(12),client.right-self->p(16),self->p(40)},self->smallFont,c.quiet,
                DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        });
        EndPaint(hwnd,&ps);return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
