// Dragging a widget while the widgets are arranged, the lines that show what it lines up with, and the marks on it.
#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/widget_place.h"
#include <windowsx.h>

namespace dx {
namespace {
constexpr wchar_t guideClass[]=L"DesktopExtension.WidgetGuide";
constexpr int cornerSize=24; // DIP.
}

// Puts the widget at a place, or gives it a size, wanted in DIP of the work area of a display. It lines up with
// what is there, or with the grid, unless loose.
void App::arrangeWidgetAt(DeskWidget& widget,const std::wstring& path,const RECT& wanted,bool sizing,bool loose,
    WidgetAxes axes) {
    if(!draftOf(widget)||!widget.window)return;
    const auto display=widgetDisplay(path,screen.rcWork);
    const UINT scale=std::max(1u,deskScale(display.dpi));
    const SIZE room=widgetRoom(display.work,scale);
    const auto shownIn=[&](const PluginWidgetPlacement& each){
        return keepWidgetInside(room,{each.x,each.y,each.x+each.width,each.y+each.height});
    };
    // The other widgets on that display, where they are shown rather than where they are saved.
    const HMONITOR target=MonitorFromRect(&display.work,MONITOR_DEFAULTTONEAREST);
    std::vector<RECT> others;
    for(const auto& other:widgetUi.deskWidgets)
        if(other.get()!=&widget&&other->window&&MonitorFromWindow(other->window,MONITOR_DEFAULTTONEAREST)==target)
            if(const auto* each=draftOf(*other))others.push_back(shownIn(*each));
    auto* placed=draftOf(widget); // After the others: taking one of them in may move the draft.
    const WidgetDraft before=*placed;
    std::vector<LONG> columns,rows;
    if(sizing&&widget.builtIn()){
        // One of the sizes it has. The saved place stays, also where the display has no room for the new size there.
        const auto dip=[&](LONG value){return static_cast<LONG>(MulDiv(static_cast<int>(value),cfg.uiScale,100));};
        sizeBuiltInDraft(*placed,nearestWidgetSize(placed->kind,{dip(wanted.right-wanted.left),dip(wanted.bottom-wanted.top)}));
    }else if(sizing){
        // The upper left corner stays; only the size changes.
        const RECT shown=shownIn(*placed);
        const auto snap=alignWidgetSize(room,{shown.left,shown.top},
            {wanted.right-wanted.left,wanted.bottom-wanted.top},others,loose,axes);
        sizeWidgetPlace(*placed,shown,snap.size,axes,display.found);
        columns=snap.columns;rows=snap.rows;
    }else{
        const SIZE size{std::min<LONG>(placed->width,room.cx),std::min<LONG>(placed->height,room.cy)};
        const auto snap=alignWidgetSpot(room,size,{wanted.left,wanted.top},others,loose,axes);
        moveWidgetPlace(*placed,path,snap.spot,axes);
        columns=snap.columns;rows=snap.rows;
    }
    if(*placed!=before){
        if(widget.builtIn())leaveWidgetCorner(*placed,widgetUi.draft);
        followStack(*placed,sizing);
        placeDeskWidget(widget,*placed,GetWindow(widget.window,GW_OWNER));
        InvalidateRect(widget.window,nullptr,FALSE);
    }
    // After the placement, which brings the widget and the bar to the front.
    showWidgetGuides(display.work,scale,columns,rows);
}

// Follows the pointer. A move picks the display most of the box is on; a resize stays on the widget's own.
void App::dragDeskWidget(DeskWidget& widget,POINT cursor) {
    const auto* placed=draftOf(widget);
    if(!placed||!widget.window)return;
    const bool loose=GetKeyState(VK_MENU)<0;
    const LONG across=cursor.x-widget.dragFrom.x,down=cursor.y-widget.dragFrom.y;
    RECT box=widget.dragBox;
    if(widget.sizing){
        const auto dip=[&](LONG pixels){
            return static_cast<LONG>(MulDiv(static_cast<int>(pixels),96,static_cast<int>(widget.dragScale)));
        };
        const RECT size{0,0,dip(box.right+across-box.left),dip(box.bottom+down-box.top)};
        arrangeWidgetAt(widget,std::wstring(placed->monitor),size,true,loose);
        return;
    }
    OffsetRect(&box,across,down);
    // No path stands for the bar's display, as in placeDeskWidget().
    const HMONITOR target=MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST);
    const std::wstring path=target==MonitorFromRect(&screen.rcMonitor,MONITOR_DEFAULTTONEAREST)?
        std::wstring{}:displayDevicePath(target);
    const auto display=widgetDisplay(path,screen.rcWork);
    const UINT scale=std::max(1u,deskScale(display.dpi));
    const POINT at=widgetDip(display.work,
        widgetDragOrigin(cursor,widget.dragFrom,widget.dragBox,widget.dragScale,scale),scale);
    arrangeWidgetAt(widget,path,{at.x,at.y,at.x,at.y},false,loose);
    markStackDrop(loose?WidgetKey{}:stackDropUnder(widget));
}

// A drag is one step, however it ends: the button released, the capture lost, or the widget or display gone.
void App::endWidgetDrag(DeskWidget& widget) {
    if(!widget.moving&&!widget.sizing)return;
    widget.moving=widget.sizing=false;
    if(GetCapture()==widget.window)ReleaseCapture();
    hideWidgetGuides();
    markStackDrop({});
    if(!widgetUi.toolbar)return;
    widgetUi.history.record(widgetUi.dragBefore,widgetPlaces());
    updateWidgetHistoryButtons();
}

void App::endWidgetDrags() {
    for(const auto& widget:widgetUi.deskWidgets)if(widget)endWidgetDrag(*widget);
}

LRESULT App::arrangeDeskWidget(DeskWidget& widget,HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    const POINT at{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    const auto onCorner=[&](POINT point){
        RECT client{};GetClientRect(hwnd,&client);
        const int corner=dip(cornerSize,deskScale(widget.dpi));
        return point.x>=client.right-corner&&point.y>=client.bottom-corner;
    };
    switch(msg){
    case WM_SETCURSOR:{
        POINT cursor{};GetCursorPos(&cursor);ScreenToClient(hwnd,&cursor);
        SetCursor(LoadCursorW(nullptr,widget.sizing||(!widget.moving&&onCorner(cursor))?IDC_SIZENWSE:IDC_SIZEALL));
        return TRUE;
    }
    case WM_LBUTTONDOWN:{
        endWidgetDrags();
        for(size_t i=0;i<widgetUi.deskWidgets.size();++i){
            if(widgetUi.deskWidgets[i].get()==&widget)selectWidget(i);
            draftOf(*widgetUi.deskWidgets[i]); // So that the state before the drag lists every widget.
        }
        widgetUi.history.endRun();
        hideWidgetGuides();
        widgetUi.dragBefore=widgetPlaces();
        GetCursorPos(&widget.dragFrom);
        GetWindowRect(hwnd,&widget.dragBox);
        widget.dragScale=std::max(1u,deskScale(widget.dpi));
        widget.dragged=false;
        widget.sizing=onCorner(at);
        widget.moving=!widget.sizing;
        SetForegroundWindow(widgetUi.toolbar); // The keys keep working, and the drag is followed everywhere.
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE:{
        if(!widget.moving&&!widget.sizing)return 0;
        POINT cursor{};GetCursorPos(&cursor);
        // A press that only selects must not move the widget onto the grid.
        if(!widget.dragged&&cursor.x==widget.dragFrom.x&&cursor.y==widget.dragFrom.y)return 0;
        widget.dragged=true;
        dragDeskWidget(widget,cursor);
        return 0;
    }
    case WM_LBUTTONUP:{
        const WidgetKey moved{widget.plugin,widget.widget},onto=widget.moving?widgetUi.stackDrop:WidgetKey{};
        const bool stacked=onto!=WidgetKey{}&&stackOnto(moved,onto);
        endWidgetDrag(widget); // Both are one step.
        if(stacked)showStacksArranged(moved);
        return 0;
    }
    case WM_CAPTURECHANGED:
        endWidgetDrag(widget);
        return 0;
    case WM_MOUSEWHEEL:
        if(widget.stack.count<2||widget.moving||widget.sizing)break;
        turnStackWheel(hwnd,GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

// Lines across the work area of the display, at what the arranged widget lines up with. Clicks pass through.
void App::showWidgetGuides(const RECT& work,UINT scale,const std::vector<LONG>& columns,
    const std::vector<LONG>& rows) {
    if(!widgetUi.toolbar)return;
    static bool classReady=false;
    if(!classReady){
        WNDCLASSW type{};
        type.hInstance=instance();
        type.lpszClassName=guideClass;
        type.lpfnWndProc=widgetGuideProc;
        if(!RegisterClassW(&type)){log(L"Widget guide class unavailable");return;}
        classReady=true;
    }
    const int thick=std::max(1,dip(1,scale));
    size_t used=0;
    const auto show=[&](int x,int y,int wide,int high){
        if(used==widgetUi.guides.size()){
            const HWND made=CreateWindowExW(
                WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST,guideClass,L"",
                WS_POPUP,x,y,wide,high,nullptr,nullptr,instance(),this);
            if(!made){log(L"Widget guide could not be created");return;}
            SetLayeredWindowAttributes(made,0,255,LWA_ALPHA);
            widgetUi.guides.push_back(made);
        }
        const HWND line=widgetUi.guides[used++];
        SetWindowPos(line,HWND_TOPMOST,x,y,wide,high,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        InvalidateRect(line,nullptr,FALSE);
    };
    // A line at the far edge of the work area stays on this side of it.
    const auto along=[&](LONG from,LONG to,LONG value){
        return static_cast<int>(std::clamp<LONG>(from+MulDiv(static_cast<int>(value),static_cast<int>(scale),96),
            from,std::max<LONG>(from,to-thick)));
    };
    for(const LONG column:columns)show(along(work.left,work.right,column),work.top,thick,height(work));
    for(const LONG row:rows)show(work.left,along(work.top,work.bottom,row),width(work),thick);
    for(size_t i=used;i<widgetUi.guides.size();++i)ShowWindow(widgetUi.guides[i],SW_HIDE);
}

void App::hideWidgetGuides() {
    for(const HWND line:widgetUi.guides)ShowWindow(line,SW_HIDE);
}

LRESULT CALLBACK App::widgetGuideProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    const auto* self=reinterpret_cast<const App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(self&&msg==WM_PAINT){
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        const auto c=self->palette();
        ui::fill(dc,ps.rcPaint,self->highContrast()?c.text:c.accent);
        EndPaint(hwnd,&ps);return 0;
    }
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_NCHITTEST)return HTTRANSPARENT;
    return DefWindowProcW(hwnd,msg,w,l);
}

void App::paintArrangeMarks(const DeskWidget& widget,HDC dc,const RECT& client) const {
    const auto c=palette();
    const bool selected=widgetUi.selected<widgetUi.deskWidgets.size()&&widgetUi.deskWidgets[widgetUi.selected].get()==&widget;
    const bool under=widgetUi.stackDrop!=WidgetKey{}&&widgetUi.stackDrop==WidgetKey{widget.plugin,widget.widget}; // Letting go stacks on it.
    RECT ring=client;
    // One-pixel rings drawn inwards, the radius shrinking with them so that the corners stay filled.
    for(int i=0;i<(under?p(6):selected?p(3):p(1));++i){
        ui::card(dc,ring,std::max(1,p(ui::widgetRadius)-i),CLR_INVALID,c.accent);
        InflateRect(&ring,-1,-1);
    }
    const RECT corner{client.right-p(18),client.bottom-p(18),client.right-p(8),client.bottom-p(8)};
    ui::card(dc,corner,p(3),c.accent);
    paintStackDots(dc,client,widget.stack,deskScale(widget.dpi));
}
} // namespace dx
