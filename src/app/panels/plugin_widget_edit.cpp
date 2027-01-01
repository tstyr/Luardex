// Arranging the widgets on screen, those of plugins and the built-in ones, for which others stand in meanwhile: they
// come above the windows, are dragged to move and by their lower right corner to resize, and a small bar undoes, keeps or cancels the result. They line up with each other and
// with the screen, or with a grid; Alt leaves them where they are put. Nothing reaches the plugins while
// arranging. Here are the bar, its keys, the beginning and the end; widget_drafts.cpp has the places being tried out and
// widget_drag.cpp the dragging.

#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/widget_place.h"

namespace dx {
namespace {
constexpr wchar_t toolbarClass[]=L"DesktopExtension.WidgetToolbar";
constexpr int arrangeKeep=1,arrangeCancel=2,arrangeReset=3,arrangeUndo=4,arrangeRedo=5,arrangeLook=6;
constexpr int toolbarWide=664,toolbarHigh=96; // DIP.
// The buttons of the bar, from the left.
constexpr std::pair<int,const wchar_t*> arrangeButtons[]{{arrangeUndo,L"元に戻す"},{arrangeRedo,L"やり直す"},{arrangeLook,L"編集・追加"},
    {arrangeKeep,L"確定"},{arrangeCancel,L"キャンセル"},{arrangeReset,L"既定に戻す"}};
}

void App::startWidgetArrange() {
    lowerWidgets();
    if(widgetUi.toolbar||full||arrangingOff())return;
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
    widgetUi.toolbar=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST,toolbarClass,L"ウィジェットの配置",WS_POPUP,
        0,0,0,0,nullptr,nullptr,instance(),this);
    if(!widgetUi.toolbar){log(L"Widget toolbar could not be created");return;}
    closeWidgetField();
    for(const auto& [id,caption]:arrangeButtons){
        const auto handle=button(widgetUi.toolbar,caption,id,0,0,0);
        if(handle)SendMessageW(handle,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    }
    layoutWidgetToolbar();
    widgetUi.draft.clear();
    takeInWidgets();
    widgetUi.selected=0;
    widgetUi.history.clear();
    updateWidgetHistoryButtons();
    for(const auto& widget:widgetUi.deskWidgets){
        if(!widget->window)continue;
        widget->hover.clear();widget->pressed.clear();
        SetWindowLongPtrW(widget->window,GWL_EXSTYLE,
            GetWindowLongPtrW(widget->window,GWL_EXSTYLE)&~static_cast<LONG_PTR>(WS_EX_TRANSPARENT));
        SetWindowPos(widget->window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        InvalidateRect(widget->window,nullptr,FALSE);
    }
    syncDeskWidgets(); // Adds those that stand in for the built-in ones.
    widgets.conceal();
    dropStackCovers();
    checkDeskCover(); // Above every window now, so none is hidden.
    ShowWindow(widgetUi.toolbar,SW_SHOW);
    SetForegroundWindow(widgetUi.toolbar);
    SetFocus(GetDlgItem(widgetUi.toolbar,arrangeKeep));
    if(widgetUi.deskWidgets.empty())toggleWidgetPanel(); // Where the first is added.
}

// The bar stays where the user dragged it while it fits there. It goes back to its default place when its size
// has changed or no display is under it, and one that reaches over an edge is moved inside the work area.
void App::layoutWidgetToolbar() {
    if(!widgetUi.toolbar)return;
    const int wide=p(toolbarWide),high=p(toolbarHigh);
    RECT now{};GetWindowRect(widgetUi.toolbar,&now);
    const bool sized=width(now)==wide&&height(now)==high;
    RECT box{now.left,now.top,now.left+wide,now.top+high};
    if(!sized||!MonitorFromRect(&now,MONITOR_DEFAULTTONULL)){
        const RECT& work=screen.rcWork;
        box.left=work.left+(static_cast<int>(width(work))-wide)/2;
        box.top=work.bottom-high-p(120);
        box.right=box.left+wide;box.bottom=box.top+high;
    }
    MONITORINFO info{sizeof(info)};
    if(GetMonitorInfoW(MonitorFromRect(&box,MONITOR_DEFAULTTONEAREST),&info))box=keepWidgetWithin(info.rcWork,box);
    if(!sized||box.left!=now.left||box.top!=now.top)
        SetWindowPos(widgetUi.toolbar,HWND_TOPMOST,box.left,box.top,wide,high,SWP_NOACTIVATE);
    crop(widgetUi.toolbar,wide,high,p(ui::cardRadius));
    constexpr int count=static_cast<int>(std::size(arrangeButtons)),each=(toolbarWide-32)/count;
    for(int i=0;i<count;++i)
        SetWindowPos(GetDlgItem(widgetUi.toolbar,arrangeButtons[i].first),nullptr,p(16+i*each),p(50),p(each-8),p(33),
            SWP_NOZORDER|SWP_NOACTIVATE);
    InvalidateRect(widgetUi.toolbar,nullptr,FALSE);
}

void App::updateWidgetHistoryButtons() {
    if(!widgetUi.toolbar)return;
    updateWidgetPanel(); // What was done may show there too.
    const bool canUndo=widgetUi.history.canUndo(),canRedo=widgetUi.history.canRedo();
    const HWND undo=GetDlgItem(widgetUi.toolbar,arrangeUndo),redo=GetDlgItem(widgetUi.toolbar,arrangeRedo);
    const HWND focused=GetFocus(); // Before the buttons change: disabling one may take the focus away.
    const std::pair<HWND,bool> states[]{{undo,canUndo},{redo,canRedo}};
    for(const auto& [handle,usable]:states){
        if(!handle||(IsWindowEnabled(handle)!=FALSE)==usable)continue;
        EnableWindow(handle,usable);
        InvalidateRect(handle,nullptr,FALSE);
    }
    // A disabled button that kept the focus would take the keys and do nothing with them. It does not go to
    // the button that keeps: the next Enter, meant for this one, would end the arranging.
    if(focused&&((focused==undo&&!canUndo)||(focused==redo&&!canRedo)))
        SetFocus(canUndo?undo:canRedo?redo:GetDlgItem(widgetUi.toolbar,arrangeCancel));
}

void App::closeWidgetArrangeParts() {
    for(const HWND line:std::exchange(widgetUi.guides,{}))DestroyWindow(line);
    widgetUi.history.clear();
    widgetUi.dragBefore.clear();
    widgetUi.stackDrop={};
}

void App::finishWidgetArrange(bool keep) {
    if(!widgetUi.toolbar)return;
    const HWND toolbar=std::exchange(widgetUi.toolbar,nullptr);
    DestroyWindow(toolbar);
    closeWidgetArrangeParts();
    if(keep){
        // The settings of a plugin's widget are not arranged here. One that was taken away keeps them.
        for(const auto& draft:widgetUi.draft){
            if(draft.plugin.empty())continue;
            auto placed=std::find_if(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),
                [&](const auto& each){return each.plugin==draft.plugin&&each.widget==draft.widget;});
            if(placed==cfg.pluginWidgets.end()){
                if(!draft.visible)continue;
                placed=cfg.pluginWidgets.insert(placed,draft);
            }
            placed->visible=draft.visible;
            placed->monitor=draft.monitor;placed->x=draft.x;placed->y=draft.y;
            placed->width=draft.width;placed->height=draft.height;placed->style=draft.style;
            placed->stackId=draft.stackId;placed->stackOrder=draft.stackOrder;placed->stackActive=draft.stackActive;
        }
        while(cfg.pluginWidgets.size()>pluginPlacementLimit){ // Those that are not shown give way.
            const auto hidden=std::find_if(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),[](const auto& each){return !each.visible;});
            if(hidden==cfg.pluginWidgets.end())break;
            cfg.pluginWidgets.erase(hidden);
        }
        for(const auto& draft:widgetUi.draft){
            if(!draft.plugin.empty())continue;
            auto placed=std::find_if(cfg.widgets.begin(),cfg.widgets.end(),[&](const auto& each){return each.id==draft.widget;});
            if(placed==cfg.widgets.end()){
                if(!draft.visible)continue;
                placed=cfg.widgets.insert(placed,WidgetPlacement{});
                placed->id=draft.widget;placed->kind=draft.kind;
            }
            placed->automatic=draft.automatic;placed->corner=draft.corner;placed->size=draft.size;placed->style=draft.style;
            placed->opacity=draft.opacity;
            placed->stackId=draft.stackId;placed->stackOrder=draft.stackOrder;placed->stackActive=draft.stackActive;
            if(draft.visible)placed->shown=true;
            if(draft.automatic)continue;
            placed->monitor=draft.monitor;placed->x=draft.x;placed->y=draft.y;
        }
        for(const auto& draft:widgetUi.draft)
            if(draft.plugin.empty()&&draft.kept&&draft.shownThere&&!draft.visible)takeOffWidget(cfg.widgets,draft.widget);
        tidyStacks();
    }
    updateWidgets(); // The built-in ones are back before those that stood in for them go.
    if(keep)settingsChanged();
    widgetUi.draft.clear();
    for(const auto& widget:widgetUi.deskWidgets){
        if(!widget->window)continue;
        widget->moving=widget->sizing=false;
        if(GetCapture()==widget->window)ReleaseCapture();
        SetWindowPos(widget->window,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        InvalidateRect(widget->window,nullptr,FALSE);
    }
    syncDeskWidgets(); // Back behind the windows, at the kept places.
}

void App::selectWidget(size_t which) {
    commitWidgetFields(); // They are of the one before.
    widgetUi.selected=which;
    for(const auto& widget:widgetUi.deskWidgets)if(widget->window)InvalidateRect(widget->window,nullptr,FALSE);
    updateWidgetPanel();
}

// Delete takes the selected widget away and Ctrl+D puts another one like it on the desktop.
bool App::widgetArrangeCommand(const MSG& msg) {
    if(HIWORD(msg.lParam)&KF_REPEAT)return false;
    if(msg.wParam==VK_DELETE){removeWidget();return true;}
    if(msg.wParam=='D'&&GetKeyState(VK_CONTROL)<0&&GetKeyState(VK_MENU)>=0){duplicateWidget();return true;}
    return false;
}

// Esc cancels and Enter keeps; Ctrl+Z undoes, Ctrl+Y and Ctrl+Shift+Z redo; the arrows move the selected widget
// a step, with Shift they resize it, and F6 picks the next one. With Alt the step is one DIP and nothing lines
// up; those arrows arrive as system keys.
bool App::widgetArrangeKey(const MSG& msg) {
    if(widgetPanelKey(msg))return true;
    if(!widgetUi.toolbar||(msg.hwnd!=widgetUi.toolbar&&!IsChild(widgetUi.toolbar,msg.hwnd)))return false;
    // The lines that an arrow showed go when it is let go. The release itself is left to the controls.
    if((msg.message==WM_KEYUP||msg.message==WM_SYSKEYUP)&&msg.wParam>=VK_LEFT&&msg.wParam<=VK_DOWN){
        hideWidgetGuides();
        return false;
    }
    const bool alt=msg.message==WM_SYSKEYDOWN;
    if(msg.message!=WM_KEYDOWN&&!alt)return false;
    const LONG x=msg.wParam==VK_LEFT?-1:msg.wParam==VK_RIGHT?1:0,y=msg.wParam==VK_UP?-1:msg.wParam==VK_DOWN?1:0;
    if(alt&&!x&&!y)return false; // Alt+F4 and the like.
    if(msg.wParam==VK_ESCAPE){finishWidgetArrange(false);return true;}
    if(msg.wParam==VK_RETURN){
        // A held Enter presses once: it must not go on from undo or redo to keeping.
        if(HIWORD(msg.lParam)&KF_REPEAT)return true;
        const int id=GetDlgCtrlID(GetFocus());
        const bool other=id==arrangeCancel||id==arrangeReset||id==arrangeUndo||id==arrangeRedo||id==arrangeLook;
        SendMessageW(widgetUi.toolbar,WM_COMMAND,MAKEWPARAM(other?id:arrangeKeep,BN_CLICKED),0);
        return true;
    }
    if(!alt&&(msg.wParam=='Z'||msg.wParam=='Y')&&GetKeyState(VK_CONTROL)<0&&GetKeyState(VK_MENU)>=0){
        stepWidgetHistory(msg.wParam=='Y'||GetKeyState(VK_SHIFT)<0);
        return true;
    }
    if(widgetUi.deskWidgets.empty())return false;
    if(!alt&&widgetArrangeCommand(msg))return true;
    if(msg.wParam==VK_F6){
        endWidgetDrags();
        selectWidget((widgetUi.selected+1)%widgetUi.deskWidgets.size());
        widgetUi.history.endRun();
        hideWidgetGuides();
        return true;
    }
    if(!x&&!y)return false;
    auto& widget=*widgetUi.deskWidgets[std::min(widgetUi.selected,widgetUi.deskWidgets.size()-1)];
    if(!widget.window)return true;
    endWidgetDrags();
    for(const auto& each:widgetUi.deskWidgets)draftOf(*each); // So that both states list every widget.
    const auto* placed=draftOf(widget);
    if(!placed)return true;
    // The keys work in DIP: a step through pixels would be lost to rounding at some scales.
    const bool sizing=GetKeyState(VK_SHIFT)<0;
    const auto display=widgetDisplay(placed->monitor,screen.rcWork);
    const SIZE room=widgetRoom(display.work,std::max(1u,deskScale(display.dpi)));
    const RECT shown=keepWidgetInside(room,
        {placed->x,placed->y,placed->x+placed->width,placed->y+placed->height});
    const LONG step=alt?1:widgetGrid;
    RECT wanted=shown;
    std::wstring path=placed->monitor;
    if(sizing&&widget.builtIn()){ // To the next of its sizes.
        auto next=*placed;
        sizeBuiltInDraft(next,nextWidgetSize(next.sized(),x+y>0));
        wanted.right=wanted.left+next.width;wanted.bottom=wanted.top+next.height;
    }
    else if(sizing){wanted.right+=x*step;wanted.bottom+=y*step;}
    else{
        OffsetRect(&wanted,x*step,y*step);
        const RECT stopped=keepWidgetInside(room,wanted);
        if(EqualRect(&stopped,&shown))return true; // Against the edge: the saved place is left as it is.
        // Shown on the primary display, a moved widget is saved there, as when it is dragged.
        if(!display.found||MonitorFromRect(&display.work,MONITOR_DEFAULTTONEAREST)==
            MonitorFromRect(&screen.rcMonitor,MONITOR_DEFAULTTONEAREST))path.clear();
    }
    const auto before=widgetPlaces();
    arrangeWidgetAt(widget,path,wanted,sizing,alt,{x!=0,y!=0}); // The axis that was not pressed stays.
    // Keys that follow each other on one widget, moving or sizing, are one step.
    widgetUi.history.record(before,widgetPlaces(),widget.plugin+L'\n'+widget.widget+(sizing?L"\nsize":L"\nmove"));
    updateWidgetHistoryButtons();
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
        else if(LOWORD(w)==arrangeLook)self->toggleWidgetPanel();
        else if(LOWORD(w)==arrangeUndo)self->stepWidgetHistory(false);
        else if(LOWORD(w)==arrangeRedo)self->stepWidgetHistory(true);
        return 0;
    case WM_CLOSE:self->finishWidgetArrange(false);return 0;
    case WM_ACTIVATE:
        if(LOWORD(w)==WA_INACTIVE)self->hideWidgetGuides(); // Its key releases go elsewhere now.
        break;
    case WM_SYSCOMMAND:
        // Letting go of Alt must not start a menu that is not there and swallow the next key.
        if((w&0xFFF0)==SC_KEYMENU)return 0;
        break;
    case WM_DISPLAYCHANGE:self->queueDeskPlacement(hwnd);return 0;
    case WM_TIMER:
        if(w!=deskPlacementTimer)break;
        self->replaceDeskWidgets(hwnd);return 0;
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
            ui::card(out,client,self->p(ui::cardRadius),CLR_INVALID,c.line);
            ui::label(out,L"ドラッグで移動、右下の印で大きさを変更、ほかの上で放すと重ねます。Alt で自由に置き、Esc で取りやめます。",
                {self->p(16),self->p(12),client.right-self->p(16),self->p(40)},self->smallFont,c.quiet,
                DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        });
        EndPaint(hwnd,&ps);return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
