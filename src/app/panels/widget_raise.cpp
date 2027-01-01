// The widgets of the desktop in front of the other windows for a while, over a dark backdrop that takes the keyboard
// and every click beside them. Those of plugins come forward themselves; the built-in ones belong to the desktop and
// cannot, so pictures of them stand there. No window of another program is moved, and no key is hooked.
#include "app/app.h"
#include "desktop/widget_picture.h"
#include "graphics/dib_canvas.h"

namespace dx {
namespace {
constexpr wchar_t backdropClass[]=L"DesktopExtension.WidgetBackdrop";
constexpr wchar_t pictureClass[]=L"DesktopExtension.WidgetPicture";
constexpr UINT lookAgain=WM_APP+1; // To the backdrop: see which window is active once the change is over.
constexpr UINT_PTR fadeTimer=1;
constexpr int backdropAlpha=118,backdropContrastAlpha=190,fadeMs=140;

bool registerOnce(const wchar_t* name,WNDPROC proc,bool& ready) {
    if(ready)return true;
    WNDCLASSW type{};
    type.hInstance=instance();
    type.lpszClassName=name;
    type.lpfnWndProc=proc;
    type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    type.hbrBackground=static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    return ready=RegisterClassW(&type)!=0;
}
}

bool App::anyWidgetPlaced() const {
    return std::any_of(cfg.widgets.begin(),cfg.widgets.end(),[](const auto& each){return each.shown;})||
        std::any_of(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),[&](const auto& each){
            return each.visible&&std::find(cfg.plugins.begin(),cfg.plugins.end(),each.plugin)!=cfg.plugins.end();
        });
}

void App::toggleRaisedWidgets() {
    if(widgetUi.backdrop){lowerWidgets();return;}
    if(exiting||full||widgetUi.toolbar||arrangingOff())return;
    if(!anyWidgetPlaced()){openRoute(routeNumber(L"settings-widgets"));return;} // Where they are switched on.
    static bool registered=false;
    if(!registerOnce(backdropClass,widgetBackdropProc,registered)){log(L"Widgets not raised: no window class");return;}
    setPanel(Panel::closed);
    const auto before=GetForegroundWindow();
    const RECT all{GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN),
        GetSystemMetrics(SM_CXVIRTUALSCREEN),GetSystemMetrics(SM_CYVIRTUALSCREEN)};
    const auto window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_LAYERED,backdropClass,uiText(L"ウィジェット").c_str(),
        WS_POPUP,all.left,all.top,all.right,all.bottom,nullptr,nullptr,instance(),this);
    if(!window){log(L"Widgets not raised: no backdrop");return;}
    // Explorer would take a window of this size for a game and put its taskbar away.
    SetPropW(window,launcherNonRude,reinterpret_cast<HANDLE>(1));
    widgetUi.backdrop=window;
    widgetUi.beforeRaise=before;
    widgetUi.raisedAt=ticks();
    const bool fade=animationsEnabled()&&SetTimer(window,fadeTimer,15,nullptr);
    SetLayeredWindowAttributes(window,0,fade?static_cast<BYTE>(1):static_cast<BYTE>(highContrast()?backdropContrastAlpha:backdropAlpha),LWA_ALPHA);
    ShowWindow(window,SW_SHOW);
    SetForegroundWindow(window); // For Esc. Without it a click still puts them back.
    if(widgetUi.backdrop!=window)return;
    syncDeskWidgets();
    updateWidgets();
}

// Everything goes back to where it was, and the keyboard to the window that had it.
void App::lowerWidgets() {
    if(!widgetUi.backdrop)return;
    closeWidgetField();
    const auto backdrop=std::exchange(widgetUi.backdrop,nullptr);
    if(!backdrop)return; // Closing the field has come back here.
    const auto before=std::exchange(widgetUi.beforeRaise,nullptr);
    dropRaisedPictures();
    syncDeskWidgets(); // Behind the other windows again.
    if(GetForegroundWindow()==backdrop&&IsWindow(before))SetForegroundWindow(before);
    DestroyWindow(backdrop);
}

void App::dropRaisedPictures() {
    for(const auto& each:widgetUi.raised)if(each.window)DestroyWindow(each.window);
    widgetUi.raised.clear();
}

// From updateWidgets(), which runs whenever what they show has changed.
void App::showRaisedPictures(const WidgetItems& items) {
    if(!widgetUi.backdrop)return;
    static bool ready=false;
    if(!registerOnce(pictureClass,DefWindowProcW,ready))return;
    std::vector<RaisedPicture> next;
    for(const auto& item:items){
        const auto spot=widgets.spot(item.id);
        if(!spot)continue; // The desktop did not take it.
        const auto old=std::find_if(widgetUi.raised.begin(),widgetUi.raised.end(),[&](const auto& each){return each.id==item.id;});
        RaisedPicture one{item.id};
        if(old!=widgetUi.raised.end())one.window=std::exchange(old->window,nullptr);
        // A click on one goes to the backdrop: there is nothing on it to press.
        if(!one.window)one.window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOPMOST,
            pictureClass,L"",WS_POPUP,spot->box.left,spot->box.top,1,1,widgetUi.backdrop,nullptr,instance(),nullptr);
        if(!one.window){log(L"A raised widget has no window");continue;}
        SIZE size{static_cast<LONG>(width(spot->box)),static_cast<LONG>(height(spot->box))};
        const auto picture=drawWidget(builtInStyle(item.kind,item.size,item.look,spot->dpi),size,widgetContent(item.kind,item.size,item.content));
        POINT origin{},at{spot->box.left,spot->box.top};
        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA}; // Over windows their text would show through.
        if(picture&&UpdateLayeredWindow(one.window,nullptr,&at,&size,picture->dc,&origin,0,&blend,ULW_ALPHA))
            ShowWindow(one.window,SW_SHOWNOACTIVATE);
        else log(L"A raised widget could not be drawn");
        next.push_back(std::move(one));
    }
    dropRaisedPictures();
    widgetUi.raised=std::move(next);
}

// Registered only while it is wanted, so that other programs can have the keys.
void App::syncWidgetKey() {
    const bool wanted=cfg.widgetKey&&!safe&&!exiting;
    if(wanted==widgetUi.keyAsked)return;
    widgetUi.keyAsked=wanted;
    if(!wanted){if(std::exchange(widgetUi.keyHeld,false))UnregisterHotKey(bar,widgetHotKey);return;}
    widgetUi.keyHeld=RegisterHotKey(bar,widgetHotKey,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'W')!=FALSE;
    if(!widgetUi.keyHeld)log(L"Widget hotkey unavailable; use --open widgets");
}

LRESULT CALLBACK App::widgetBackdropProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!self)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_NCDESTROY:RemovePropW(hwnd,launcherNonRude);break;
    case WM_TIMER:{
        if(w!=fadeTimer)break;
        const auto past=ticks()-self->widgetUi.raisedAt;
        const int full=self->highContrast()?backdropContrastAlpha:backdropAlpha;
        if(past>=fadeMs)KillTimer(hwnd,fadeTimer);
        SetLayeredWindowAttributes(hwnd,0,static_cast<BYTE>(past>=fadeMs?full:std::max<ULONGLONG>(1,full*past/fadeMs)),LWA_ALPHA);
        return 0;
    }
    case WM_LBUTTONUP:case WM_RBUTTONUP:case WM_CLOSE:self->lowerWidgets();return 0;
    case WM_KEYDOWN:if(w==VK_ESCAPE){self->lowerWidgets();return 0;}break;
    // Posted: which window comes next is only known after this. The field of a widget may be it, and gives the
    // keyboard back here when it closes.
    case WM_ACTIVATE:if(LOWORD(w)==WA_INACTIVE)PostMessageW(hwnd,lookAgain,0,0);return 0;
    case lookAgain:{
        const auto front=GetForegroundWindow();
        if(front&&front!=hwnd&&front!=self->widgetUi.field.window)self->lowerWidgets();
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
