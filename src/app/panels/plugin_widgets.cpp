// The widgets of plugins on the desktop: one window each, owned by the window that holds the desktop icons, so
// that it takes clicks, stays behind every application window and survives "show desktop". Their views are
// painted here from the parts alone, without child controls, so that a click never takes the focus from the
// window the user is working in.
#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/plugin_reason.h"
#include "plugins/widget_place.h"
#include <windowsx.h>

namespace dx {
std::wstring displayDevicePath(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DISPLAY_DEVICEW device{sizeof(device)};
    if(!GetMonitorInfoW(monitor,&info)||!EnumDisplayDevicesW(info.szDevice,0,&device,EDD_GET_DEVICE_INTERFACE_NAME))
        return {};
    return device.DeviceID;
}
// The work area of the display with this device path, or the fallback while it is not connected.
RECT widgetWork(const std::wstring& path,const RECT& fallback) {
    struct Search { const std::wstring* path; RECT work; } search{&path,fallback};
    if(!path.empty())EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR monitor,HDC,LPRECT,LPARAM context)->BOOL{
        auto& wanted=*reinterpret_cast<Search*>(context);
        MONITORINFO info{sizeof(info)};
        if(displayDevicePath(monitor)!=*wanted.path||!GetMonitorInfoW(monitor,&info))return TRUE;
        wanted.work=info.rcWork;
        return FALSE;
    },reinterpret_cast<LPARAM>(&search));
    return search.work;
}
namespace {
constexpr wchar_t deskWidgetClass[]=L"DesktopExtension.PluginWidget";
constexpr wchar_t deskWidgetProp[]=L"DesktopExtension.DeskWidget";
constexpr int widgetRadius=ui::widgetRadius; // DIP, as widgetPadding.

// sliderTrack() answers inside a control; a widget paints its slider where it is.
RECT sliderLine(RECT area,int pad,int line) {
    RECT track=sliderTrack({0,0,static_cast<LONG>(width(area)),static_cast<LONG>(height(area))},pad,line);
    OffsetRect(&track,area.left,area.top);
    return track;
}

// Null unless exactly one installed plugin has this id and declares this widget.
const PluginWidget* declaredWidget(const std::vector<PluginManifestResult>& found,const std::wstring& plugin,
    const std::wstring& widget) {
    const PluginWidget* result=nullptr;
    int matches=0;
    for(const auto& entry:found)
        if(entry.manifest&&entry.manifest->id==plugin){ ++matches; result=entry.manifest->widget(widget); }
    return matches==1?result:nullptr;
}
}

void App::closeDeskWidgets() {
    closeWidgetField();
    if(widgetToolbar)DestroyWindow(std::exchange(widgetToolbar,nullptr));
    for(const auto& widget:deskWidgets)if(widget->window)DestroyWindow(widget->window);
    deskWidgets.clear();
    viewArt.clear();
}

void App::syncDeskWidgets() {
    if(exiting)return;
    // Nothing is shown in safe mode or a review run, and nothing is asked for while the desktop is covered.
    const bool none=safe||exercise||!reviewAssets.empty()||!plugins;
    if(none||full||widgetToolbar)closeWidgetField();
    if(widgetToolbar&&(none||full)){ finishWidgetArrange(false); return; } // That comes back here.
    std::vector<PluginWidgetRequest> requests;
    std::vector<std::unique_ptr<DeskWidget>> next;
    const auto wanted=[&](const PluginWidgetPlacement& placed){
        return placed.visible&&std::find(cfg.plugins.begin(),cfg.plugins.end(),placed.plugin)!=cfg.plugins.end();
    };
    if(!none&&std::any_of(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),wanted)){
        if(!deskPlugins)deskPlugins=discoverPlugins(pluginFolder());
        // The desktop is only looked up (which messages Explorer) while no window is on it already.
        HWND owner{};
        for(const auto& widget:deskWidgets)
            if(widget->window)if(const HWND current=GetWindow(widget->window,GW_OWNER);
                current&&FindWindowExW(current,nullptr,L"SHELLDLL_DefView",nullptr))owner=current;
        if(!owner)owner=DesktopHost::icons();
        for(const auto& placed:cfg.pluginWidgets){
            if(!wanted(placed))continue;
            const auto* declared=declaredWidget(*deskPlugins,placed.plugin,placed.widget);
            if(!declared)continue;
            std::vector<PluginValue> values;
            if(declared->settings){
                winrt::Windows::Data::Json::JsonObject stored;
                if(!winrt::Windows::Data::Json::JsonObject::TryParse(placed.settings,stored))stored={};
                values=pluginValuesFrom(*declared->settings,stored);
            }
            // The size it is shown at: placeDeskWidget() makes one saved for a larger screen fit.
            const RECT work=widgetWork(placed.monitor,screen.rcWork);
            const int scale=std::max(1,p(96));
            const RECT spot=keepWidgetInside({MulDiv(static_cast<int>(width(work)),96,scale),
                MulDiv(static_cast<int>(height(work)),96,scale)},{placed.x,placed.y,placed.x+placed.width,placed.y+placed.height});
            if(!full)requests.push_back({placed.plugin,placed.widget,std::move(values),
                widgetPartsRoom(static_cast<int>(width(spot)),static_cast<int>(height(spot)))});
            const auto old=std::find_if(deskWidgets.begin(),deskWidgets.end(),[&](const auto& widget){
                return widget&&widget->plugin==placed.plugin&&widget->widget==placed.widget;
            });
            auto widget=old!=deskWidgets.end()?std::move(*old):std::make_unique<DeskWidget>();
            widget->plugin=placed.plugin;
            widget->widget=placed.widget;
            widget->name=declared->name;
            placeDeskWidget(*widget,shownPlacement(placed),owner);
            next.push_back(std::move(widget));
        }
    }
    for(const auto& widget:deskWidgets)if(widget&&widget->window)DestroyWindow(widget->window);
    deskWidgets=std::move(next);
    if(widgetToolbar&&deskWidgets.empty())finishWidgetArrange(false); // Nothing left to arrange.
    if(plugins)plugins->setWidgets(std::move(requests));
    updateDeskWidgets();
    placeWidgetField(); // Its widget may have moved, or the fonts changed.
    trimViewArtwork();
}

void App::placeDeskWidget(DeskWidget& widget,const PluginWidgetPlacement& placed,HWND owner) {
    if(widget.window&&GetWindow(widget.window,GW_OWNER)!=owner){ DestroyWindow(widget.window); widget.window=nullptr; }
    if(!owner)return; // Explorer is not there; reconnect() tries again.
    const RECT work=widgetWork(placed.monitor,screen.rcWork);
    const int scale=std::max(1,p(96));
    const SIZE room{MulDiv(static_cast<int>(width(work)),96,scale),MulDiv(static_cast<int>(height(work)),96,scale)};
    const RECT spot=keepWidgetInside(room,{placed.x,placed.y,placed.x+placed.width,placed.y+placed.height});
    const RECT box{work.left+p(spot.left),work.top+p(spot.top),work.left+p(spot.right),work.top+p(spot.bottom)};
    if(!widget.window){
        static bool classReady=false;
        if(!classReady){
            WNDCLASSW type{};
            type.hInstance=instance();
            type.lpszClassName=deskWidgetClass;
            type.lpfnWndProc=deskWidgetProc;
            type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
            if(!RegisterClassW(&type)){log(L"Widget class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
            classReady=true;
        }
        widget.window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED,deskWidgetClass,
            widget.name.c_str(),WS_POPUP,box.left,box.top,1,1,owner,nullptr,instance(),this);
        if(!widget.window){log(L"Widget window could not be created");return;}
        SetPropW(widget.window,deskWidgetProp,&widget);
        widget.shown.reset();
        widget.layout={};
    }
    SetLayeredWindowAttributes(widget.window,0,static_cast<BYTE>(std::clamp(cfg.widgetOpacity,35,100)*255/100),LWA_ALPHA);
    // Below every other window the owner has; applications are above the owner itself. Above them all while
    // being arranged.
    SetWindowPos(widget.window,widgetToolbar?HWND_TOPMOST:HWND_BOTTOM,box.left,box.top,static_cast<int>(width(box)),
        static_cast<int>(height(box)),SWP_NOACTIVATE);
    // The arranging bar stays above, so that a widget put over it does not take its buttons.
    if(widgetToolbar)SetWindowPos(widgetToolbar,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    crop(widget.window,static_cast<int>(width(box)),static_cast<int>(height(box)),p(widgetRadius));
    layoutDeskWidget(widget);
    ShowWindow(widget.window,full?SW_HIDE:SW_SHOWNOACTIVATE);
}

void App::layoutDeskWidget(DeskWidget& widget) {
    widget.layout={};
    if(!widget.window||!widget.shown)return;
    RECT client{};
    GetClientRect(widget.window,&client);
    widget.layout=layoutPluginView(widget.view,std::max(0,static_cast<int>(width(client))-2*p(widgetPadding)),
        viewMetrics());
}

void App::updateDeskWidgets() {
    if(!plugins||deskWidgets.empty())return;
    const auto statuses=plugins->status();
    for(const auto& widget:deskWidgets){
        if(!widget->window)continue;
        std::shared_ptr<const ViewNode> view;
        std::wstring failed;
        uint64_t answered=0;
        for(const auto& each:statuses){
            if(each.id!=widget->plugin)continue;
            // A new process has not been sent the inputs the old one was.
            if(each.generation!=widget->generation){widget->generation=each.generation;widget->sent=widget->reflected=0;}
            if(each.state==PluginState::failed)failed=L"停止しました\n"+describePluginReason(each.error);
            for(const auto& state:each.widgets)if(state.id==widget->widget){view=state.view;answered=state.inputs;}
        }
        bool changed=false;
        if(!failed.empty()){
            changed=widget->message!=failed;
            widget->message=failed;
            widget->shown.reset();
            widget->view={};
            widget->layout={};
        }else if(view&&answered>=widget->sent&&(view!=widget->shown||answered!=widget->reflected)){
            // What the user did stays on screen until a view drawn after it arrives, even an unchanged one.
            widget->reflected=answered;
            // A slider being dragged keeps the user's value: the plugin has not seen the latest one yet.
            const auto* dragged=widget->pressed.empty()?nullptr:viewPart(widget->view,widget->pressed);
            std::optional<double> kept;
            if(dragged&&dragged->type==ViewType::slider)kept=dragged->value;
            widget->shown=view;
            widget->view=*view;
            keepViewDrafts(widget->view,widget->drafts,widgetField.widget==widget.get()?widgetField.id:std::wstring{});
            widget->message.clear();
            if(kept)if(auto* part=const_cast<ViewNode*>(viewPart(widget->view,widget->pressed));
                part&&part->type==ViewType::slider)part->value=std::clamp(*kept,part->minimum,part->maximum);
            layoutDeskWidget(*widget);
            changed=true;
        }else if(!widget->shown&&widget->message!=L"読み込み中…"){
            // Also after a failure that a restart has cleared. A view already shown stays while covered.
            widget->message=L"読み込み中…";
            changed=true;
        }
        // With nothing to use, clicks pass to the desktop icons underneath.
        const bool usable=widgetToolbar||(widget->message.empty()&&std::any_of(widget->layout.parts.begin(),
            widget->layout.parts.end(),
            [](const ViewPlacement& part){return viewInteractive(part.node->type)&&!part.node->disabled;}));
        const auto style=GetWindowLongPtrW(widget->window,GWL_EXSTYLE);
        const auto wanted=usable?style&~static_cast<LONG_PTR>(WS_EX_TRANSPARENT):style|WS_EX_TRANSPARENT;
        if(wanted!=style)SetWindowLongPtrW(widget->window,GWL_EXSTYLE,wanted);
        if(changed)InvalidateRect(widget->window,nullptr,FALSE);
        if(changed&&widgetField.widget==widget.get())placeWidgetField();
    }
    trimViewArtwork();
}

bool App::giveDeskWidget(DeskWidget& widget,PluginPanelInput input) {
    std::vector<PluginPanelInput> inputs;
    if(widgetField.widget==&widget)inputs=widgetField.live.before(std::move(input));
    else inputs.push_back(std::move(input));
    bool taken=false;
    for(auto& each:inputs){
        const auto number=plugins?plugins->widgetInput(widget.plugin,widget.widget,std::move(each)):0;
        if(number)widget.sent=number;
        taken=number!=0; // Of the last one, which is what was asked for.
    }
    if(taken)return true;
    if(widget.shown){
        widget.view=*widget.shown;
        keepViewDrafts(widget.view,widget.drafts,widgetField.widget==&widget?widgetField.id:std::wstring{});
        layoutDeskWidget(widget);
        if(widget.window)InvalidateRect(widget.window,nullptr,FALSE);
    }
    return false;
}

void App::paintDeskWidget(DeskWidget& widget,HDC dc,const RECT& client) {
    const auto c=palette();
    const int pad=p(widgetPadding);
    ui::fill(dc,client,c.base);
    ui::card(dc,client,p(widgetRadius),CLR_INVALID,c.line);
    if(!widget.message.empty()){
        const int top=client.top+pad;
        ui::label(dc,widget.name,{pad,top,client.right-pad,top+p(18)},smallFont,c.quiet,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        ui::label(dc,widget.message,{pad,top+p(24),client.right-pad,client.bottom-pad},font,c.text,
            DT_WORDBREAK|DT_END_ELLIPSIS);
        if(widgetToolbar)paintArrangeMarks(widget,dc,client);
        return;
    }
    const auto sizes=viewMetrics();
    for(const auto& part:widget.layout.parts){
        const auto& node=*part.node;
        RECT box=part.box;
        OffsetRect(&box,pad,pad);
        ViewPartState state;
        state.pressed=!node.id.empty()&&node.id==widget.pressed;
        state.hover=!node.id.empty()&&node.id==widget.hover&&!node.disabled;
        if(node.type==ViewType::slider){
            drawViewPart(dc,node,{box.left,box.top,box.right,box.top+sizes.caption},{});
            const RECT area{box.left,box.top+sizes.caption,box.right,box.bottom};
            const auto share=static_cast<int>(std::lround(100.0*viewSliderPosition(node)/
                std::max(1,viewSliderCount(node))));
            ui::progress(dc,sliderLine(area,p(10),p(5)),share,c,!node.disabled);
        }else if(node.type==ViewType::list){
            int top=box.top;
            if(!node.text.empty()){
                drawViewPart(dc,node,{box.left,top,box.right,top+sizes.caption},{});
                top+=sizes.caption;
            }
            // A widget does not scroll: the rows that fit are the first ones.
            for(size_t i=0;i<node.entries.size()&&i<static_cast<size_t>(sizes.listRows);++i){
                const RECT row{box.left,top,box.right,top+sizes.listRow};
                drawViewRow(dc,node,i,row,c.base,node.entries[i].id==node.selected,false);
                top+=sizes.listRow;
            }
        }else drawViewPart(dc,node,box,state);
    }
    if(widgetToolbar)paintArrangeMarks(widget,dc,client);
}

LRESULT CALLBACK App::deskWidgetProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    auto* widget=static_cast<DeskWidget*>(GetPropW(hwnd,deskWidgetProp));
    if(msg==WM_NCDESTROY){
        RemovePropW(hwnd,deskWidgetProp);
        // Explorer takes the windows it owns with it.
        if(widget&&widget->window==hwnd){
            widget->window=nullptr;widget->shown.reset();widget->layout={};
            if(self&&self->widgetField.widget==widget)self->closeWidgetField();
        }
    }
    return self&&widget?self->deskWidgetMessage(*widget,hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}

LRESULT App::deskWidgetMessage(DeskWidget& widget,HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    const int pad=p(widgetPadding);
    const POINT at{GET_X_LPARAM(l)-pad,GET_Y_LPARAM(l)-pad};
    const auto part=[&](const std::wstring& id)->const ViewPlacement*{
        for(const auto& placement:widget.layout.parts)if(!id.empty()&&placement.node->id==id)return &placement;
        return nullptr;
    };
    // Last in whatever calls it: a refused input puts the view back, so parts of the old one are gone.
    const auto send=[&](PluginPanelInput input){giveDeskWidget(widget,std::move(input));};
    // The layout hands out const parts; the widget owns the view they are in and records the user's input there.
    const auto slide=[&](const ViewPlacement& placement){
        auto& node=const_cast<ViewNode&>(*placement.node);
        const RECT track=sliderLine(placement.box,p(10),p(5));
        const double share=std::clamp((at.x-track.left)/static_cast<double>(std::max<LONG>(1,width(track))),0.0,1.0);
        const double value=viewSliderValue(node,static_cast<int>(std::lround(share*viewSliderCount(node))));
        if(value==node.value)return;
        node.value=value;
        InvalidateRect(hwnd,nullptr,FALSE);
        send({node.id,value});
    };
    // While arranging, the pointer moves and sizes the widget instead of using it.
    if(widgetToolbar&&(msg==WM_SETCURSOR||msg==WM_CAPTURECHANGED||(msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)))
        return arrangeDeskWidget(widget,hwnd,msg,w,l);
    switch(msg){
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_ERASEBKGND:return 1;
    case WM_CLOSE:return 0;
    case WM_PAINT:{
        PAINTSTRUCT ps{};const auto dc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC out){paintDeskWidget(widget,out,client);});
        EndPaint(hwnd,&ps);return 0;
    }
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&track);
        if(const auto* dragged=part(widget.pressed);dragged&&dragged->node->type==ViewType::slider){
            slide(*dragged);
            return 0;
        }
        const auto* under=viewHit(widget.layout,at);
        const auto hover=under?under->node->id:std::wstring{};
        if(hover!=widget.hover){widget.hover=hover;InvalidateRect(hwnd,nullptr,FALSE);}
        return 0;
    }
    case WM_MOUSELEAVE:
        if(!widget.hover.empty()){widget.hover.clear();InvalidateRect(hwnd,nullptr,FALSE);}
        return 0;
    case WM_LBUTTONDOWN:{
        // A widget does not become active, which would close it. Later: that changes the active window.
        if(widgetField.window)PostMessageW(widgetField.window,WM_CLOSE,0,0);
        const auto* under=viewHit(widget.layout,at);
        if(!under)return 0;
        widget.pressed=under->node->id;
        SetCapture(hwnd);
        if(under->node->type==ViewType::slider)slide(*under);
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    case WM_LBUTTONUP:{
        const auto pressed=std::exchange(widget.pressed,{});
        if(GetCapture()==hwnd)ReleaseCapture();
        const auto* under=viewHit(widget.layout,at);
        if(under&&!pressed.empty()&&under->node->id==pressed){
            auto& node=const_cast<ViewNode&>(*under->node);
            if(node.type==ViewType::button)send({node.id});
            else if(node.type==ViewType::field){widget.wanted=node.id;PostMessageW(hwnd,openWidgetFieldLater,0,0);}
            else if(node.type==ViewType::toggle){ node.on=!node.on; send({node.id,{},node.on}); }
            else if(node.type==ViewType::list){
                const auto sizes=viewMetrics();
                const int top=under->box.top+(node.text.empty()?0:sizes.caption);
                const int row=at.y<top?-1:(at.y-top)/std::max(1,sizes.listRow);
                if(row>=0&&row<static_cast<int>(node.entries.size())&&row<sizes.listRows){
                    node.selected=node.entries[static_cast<size_t>(row)].id;
                    send({node.id,{},{},node.selected});
                }
            }
        }
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if(!widget.pressed.empty()){widget.pressed.clear();InvalidateRect(hwnd,nullptr,FALSE);}
        return 0;
    case openWidgetFieldLater:{
        const auto* node=viewPart(widget.view,std::exchange(widget.wanted,{}));
        if(node&&node->type==ViewType::field&&!node->disabled&&!widgetToolbar&&!full)openWidgetField(widget,*node);
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
