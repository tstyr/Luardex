// The widgets of plugins on the desktop: one window each, owned by the window that holds the desktop icons, so
// that it takes clicks, stays behind every application window and survives "show desktop". Their views are
// painted from the parts alone (widget_view.cpp), without child controls, so that a click never takes the focus
// from the window the user is working in.
#include "app/app.h"
#include "app/display_area.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/plugin_reason.h"
#include "plugins/widget_idle.h"
#include "plugins/widget_place.h"
#include <shellscalingapi.h>

#pragma comment(lib,"shcore.lib")

namespace dx {
std::wstring displayDevicePath(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DISPLAY_DEVICEW device{sizeof(device)};
    if(!GetMonitorInfoW(monitor,&info)||!EnumDisplayDevicesW(info.szDevice,0,&device,EDD_GET_DEVICE_INTERFACE_NAME))
        return {};
    return device.DeviceID;
}
WidgetDisplay widgetDisplay(const std::wstring& path,const RECT& primaryWork) {
    struct Search { const std::wstring* path; WidgetDisplay display; } search{&path,{primaryWork,0,path.empty()}};
    if(!path.empty())EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR monitor,HDC,LPRECT,LPARAM context)->BOOL{
        auto& wanted=*reinterpret_cast<Search*>(context);
        MONITORINFO info{sizeof(info)};
        if(displayDevicePath(monitor)!=*wanted.path||!GetMonitorInfoW(monitor,&info))return TRUE;
        wanted.display={info.rcWork,0,true};
        if(!(info.dwFlags&MONITORINFOF_PRIMARY)){
            UINT across=0,down=0;
            // Without an answer the widget is drawn at the scale of the primary display, as it used to be.
            if(SUCCEEDED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&across,&down)))wanted.display.dpi=across;
        }
        return FALSE;
    },reinterpret_cast<LPARAM>(&search));
    return search.display;
}
const PluginWidget* declaredWidget(const std::vector<PluginManifestResult>& found,const std::wstring& plugin,
    const std::wstring& widget) {
    const PluginWidget* result=nullptr;
    int matches=0;
    for(const auto& entry:found)
        if(entry.manifest&&entry.manifest->id==plugin){ ++matches; result=entry.manifest->widget(widget); }
    return matches==1?result:nullptr;
}
namespace {
constexpr wchar_t deskWidgetClass[]=L"DesktopExtension.PluginWidget";
constexpr wchar_t deskWidgetProp[]=L"DesktopExtension.DeskWidget";
constexpr int widgetRadius=ui::widgetRadius; // DIP, as widgetPadding.

// Where a widget is shown on its display, in DIP of the display's scale: one saved for a larger screen is made to fit.
RECT shownSpot(const RECT& work,UINT scale,const PluginWidgetPlacement& placed) {
    return keepWidgetInside(widgetRoom(work,scale),{placed.x,placed.y,placed.x+placed.width,placed.y+placed.height});
}
}

void App::queueDeskPlacement(HWND window) {
    if(widgetUi.displayChange.pending()||exiting)return;
    if(SetTimer(window,deskPlacementTimer,deskPlacementDelay,nullptr))widgetUi.displayChange.ask();
}

void App::deskWorkAreaChanged(const DeskWidget& widget) {
    MONITORINFO info{sizeof(info)};
    const HMONITOR shown=MonitorFromWindow(widget.window,MONITOR_DEFAULTTONEAREST);
    if(!GetMonitorInfoW(shown,&info))return;
    if(!widgetPlaceOutdated(widget.placedWork,info.rcWork))return;
    if(shown==monitor)updateWorkArea(screen,info); // The bar may hear of it after the widgets.
    queueDeskPlacement(widget.window);
}

void App::replaceDeskWidgets(HWND window) {
    KillTimer(window,deskPlacementTimer);
    // Not when another placement has answered the change meanwhile.
    if(widgetUi.displayChange.pending())syncDeskWidgets();
}

void App::closeDeskWidgets() {
    closeWidgetField();
    dropRaisedPictures();
    if(widgetUi.backdrop)DestroyWindow(std::exchange(widgetUi.backdrop,nullptr));
    if(widgetUi.toolbar)DestroyWindow(std::exchange(widgetUi.toolbar,nullptr));
    closeWidgetArrangeParts();
    for(const auto* held:{&widgetUi.deskWidgets,&widgetUi.deskBehind})for(const auto& widget:*held)if(widget->window)DestroyWindow(widget->window);
    widgetUi.deskWidgets.clear();
    widgetUi.deskBehind.clear();
    dropStackCovers();
    viewArt.clear();
    widgetUi.deskFonts.clear();
}

void App::syncDeskWidgets() {
    if(exiting)return;
    // Whichever placement comes first after a change of the displays answers it, for the bar and a drag too.
    if(widgetUi.displayChange.take()&&widgetUi.toolbar){
        endWidgetDrags(); // The display under it may be gone, or another size.
        layoutWidgetToolbar();
        layoutWidgetPanel();
    }
    hideWidgetGuides(); // The widgets they belong to may move.
    // Nothing is shown in safe mode or a review run, and nothing is asked for while the desktop is covered.
    const bool off=arrangingOff(),none=off||!plugins;
    if(none||full||widgetUi.toolbar)closeWidgetField();
    if(widgetUi.toolbar&&(off||full)){ finishWidgetArrange(false); return; } // That comes back here.
    if(widgetUi.backdrop&&(off||full)){ lowerWidgets(); return; } // So does this.
    std::vector<std::unique_ptr<DeskWidget>> next,behind;
    std::pair<std::wstring,std::wstring> selected;
    if(const auto* widget=widgetUi.toolbar?selectedWidget():nullptr)selected={widget->plugin,widget->widget};
    if(widgetUi.toolbar)takeInWidgets();
    const auto listed=arrangedPluginWidgets();
    const auto wanted=[&](const PluginWidgetPlacement& placed){
        return placed.visible&&std::find(cfg.plugins.begin(),cfg.plugins.end(),placed.plugin)!=cfg.plugins.end();
    };
    if(!none&&std::any_of(listed.begin(),listed.end(),wanted)){
        if(!widgetUi.deskPlugins)widgetUi.deskPlugins=discoverPlugins(pluginFolder());
        const auto members=stackMembers();
        // The desktop is only looked up (which messages Explorer) while no window is on it already.
        HWND owner{};
        for(const auto& widget:widgetUi.deskWidgets)
            if(widget->window&&!widget->builtIn())if(const HWND current=GetWindow(widget->window,GW_OWNER);
                current&&FindWindowExW(current,nullptr,L"SHELLDLL_DefView",nullptr))owner=current;
        if(!owner)owner=DesktopHost::icons();
        for(const auto& placed:listed){
            if(!wanted(placed))continue;
            const auto* declared=declaredWidget(*widgetUi.deskPlugins,placed.plugin,placed.widget);
            // With no manifest to read for the plugin, its place stays: it says why the plugin is not running, or
            // goes on as it was while that still runs. A plugin that is there without this widget shows nothing.
            if(!declared&&!pluginNotFound(*widgetUi.deskPlugins,placed.plugin))continue;
            std::optional<std::vector<PluginValue>> values;
            if(declared){
                values.emplace();
                if(declared->settings){
                    winrt::Windows::Data::Json::JsonObject stored;
                    if(!winrt::Windows::Data::Json::JsonObject::TryParse(placed.settings,stored))stored={};
                    *values=pluginValuesFrom(*declared->settings,stored);
                }
            }
            std::unique_ptr<DeskWidget> widget;
            for(auto* held:{&widgetUi.deskWidgets,&widgetUi.deskBehind})for(auto& old:*held)
                if(old&&old->plugin==placed.plugin&&old->widget==placed.widget)widget=std::move(old);
            if(behindInStack(members,placed.plugin,placed.widget)){
                if(widget)behind.push_back(std::move(widget)); // One that was never in front is made once it is.
                continue;
            }
            if(!widget)widget=std::make_unique<DeskWidget>();
            widget->plugin=placed.plugin;
            widget->widget=placed.widget;
            const auto& name=declared?declared->name:widget->name.empty()?placed.plugin:widget->name;
            const bool renamed=widget->name!=name;
            widget->name=name;
            if(widget->window&&renamed)SetWindowTextW(widget->window,deskWidgetTitle(*widget).c_str());
            widget->undeclared=!declared;
            if(!full){
                // While arranging, what is being tried out as of the last choice: a drag asks the plugin for nothing.
                const auto display=widgetDisplay(placed.monitor,screen.rcWork);
                const RECT spot=shownSpot(display.work,std::max(1u,deskScale(display.dpi)),placed);
                placeRequest(widget->request,placed.plugin,placed.widget,std::move(values),
                    widgetPartsRoom(width(spot),height(spot)),placed.style);
            }
            noteStack(*widget,members);
            placeDeskWidget(*widget,shownPlacement(placed),owner);
            next.push_back(std::move(widget));
        }
    }
    if(widgetUi.toolbar)syncBuiltInStandIns(next,DesktopHost::icons());
    for(const auto* held:{&widgetUi.deskWidgets,&widgetUi.deskBehind})for(const auto& widget:*held)if(widget&&widget->window){
        endWidgetDrag(*widget); // Taken off while being dragged.
        DestroyWindow(widget->window);
    }
    widgetUi.deskWidgets=std::move(next);
    widgetUi.deskBehind=std::move(behind);
    dropUnusedDeskFonts();
    if(widgetUi.toolbar){ // Another one may have come before the selected one, or that one gone.
        const auto same=std::find_if(widgetUi.deskWidgets.begin(),widgetUi.deskWidgets.end(),[&](const auto& widget){
            return widget->plugin==selected.first&&widget->widget==selected.second;
        });
        selectWidget(same!=widgetUi.deskWidgets.end()?static_cast<size_t>(same-widgetUi.deskWidgets.begin()):
            widgetUi.deskWidgets.empty()?0:std::min(widgetUi.selected,widgetUi.deskWidgets.size()-1));
    }
    // Once the one in front is there, so that nothing is seen between them, and once both lists are whole: closing a field
    // and ending a drag go through them.
    for(const auto& widget:widgetUi.deskBehind){
        endWidgetDrag(*widget);
        if(widgetUi.field.widget==widget.get())closeWidgetField();
        if(widget->window)ShowWindow(widget->window,SW_HIDE);
        restBehind(*widget);
    }
    // Once they are where they will be.
    for(const auto& widget:widgetUi.deskWidgets)markDeskWidget(*widget);
    syncWidgetShield(); // For those that have just come, and after a change of the scene.
    requestDeskWidgets();
    paceDeskWidgets();
    updateDeskWidgets();
    placeWidgetField(); // Its widget may have moved, or the fonts changed.
    trimViewArtwork();
    // Which of a stack is in front may depend on the plugins, which have only been read here.
    if(!widgetUi.toolbar&&widgetUi.stacksShown&&*widgetUi.stacksShown!=stackMembers())updateWidgets();
}

bool App::widgetShieldOn() const {
    return widgetShieldActive(liveUi.privacy,layoutProfile(activeLayout).privacyShield);
}

bool App::deskWidgetShielded(const DeskWidget& widget) const {
    return !widget.builtIn()&&pluginWidgetShielded(widgetShieldOn(),widget.plugin,widget.widget);
}

// What a screen reader says of the widget. Its name is that of the manifest, and nothing of what it shows.
std::wstring App::deskWidgetTitle(const DeskWidget& widget) const {
    return widget.shielded?widget.name+L": "+uiText(L"プライバシー保護中"):widget.name;
}

void App::syncWidgetShield() {
    if(exiting)return;
    if(!liveUi.tasks.items().empty())activityChanged(); // The names of tasks are hidden with the widgets.
    for(const auto& widget:widgetUi.deskWidgets){
        const bool shielded=deskWidgetShielded(*widget);
        if(shielded==widget->shielded)continue;
        widget->shielded=shielded;
        if(shielded){
            // A field left open would go on showing what was typed, and a press would still reach the plugin.
            if(widgetUi.field.widget==widget.get())closeWidgetField();
            widget->hover.clear();widget->pressed.clear();widget->wanted.clear();
            // While arranging, the capture is that of a drag, which goes on.
            if(!widgetUi.toolbar&&widget->window&&GetCapture()==widget->window)ReleaseCapture();
        }
        if(!widget->window)continue;
        SetWindowTextW(widget->window,deskWidgetTitle(*widget).c_str());
        useDeskWidget(*widget);
        InvalidateRect(widget->window,nullptr,FALSE);
    }
}

// With nothing to use, clicks pass to the desktop icons underneath. Behind the shield only a stack is left to turn.
void App::useDeskWidget(DeskWidget& widget) {
    if(!widget.window||widget.builtIn())return;
    const bool parts=!deskWidgetShielded(widget)&&widget.message.empty()&&std::any_of(widget.layout.parts.begin(),
        widget.layout.parts.end(),
        [](const ViewPlacement& part){return viewInteractive(part.node->type)&&!part.node->disabled;});
    const bool usable=widgetUi.toolbar||widget.stack.count>1||parts;
    const auto style=GetWindowLongPtrW(widget.window,GWL_EXSTYLE);
    const auto wanted=usable?style&~static_cast<LONG_PTR>(WS_EX_TRANSPARENT):style|WS_EX_TRANSPARENT;
    if(wanted!=style)SetWindowLongPtrW(widget.window,GWL_EXSTYLE,wanted);
}

// Nothing is asked for one behind another. What it is asked for later is drawn from nothing and counts its inputs anew.
void App::restBehind(DeskWidget& widget) {
    widget.hidden=true;
    widget.coveredBy=nullptr;
    widget.sent=widget.reflected=0;
    widget.hover.clear();widget.pressed.clear();
    widget.over=false;
    widget.stackId.clear();widget.stack={};
}

bool App::markDeskWidget(DeskWidget& widget) {
    RECT area{};
    const CoverWindow* cover=widget.window&&GetWindowRect(widget.window,&area)?
        widgetCover(area,deskScale(widget.dpi),tracker.covers(),widget.seenUnder):nullptr;
    const bool hidden=widgetHidden(cfg.widgetPause||layoutProfile(activeLayout).suspendHeavyPlugins,full,widgetUi.toolbar||widgetUi.backdrop,widgetUi.field.widget==&widget,
        cover!=nullptr);
    const HWND behind=hidden&&!full?cover->window:nullptr;
    const auto mark=markWidget(widget,hidden,behind);
    // For finding out why a widget stood still, such as one behind a window that shows it through. A window that has
    // gone since the list was read has no name left to say.
    if(mark.named&&IsWindow(behind)&&firstCover(widgetUi.namedCovers,behind))
        log(L"Widget updates paused behind "+coverName(processPath(behind),windowClassName(behind)));
    return mark.changed;
}

// Windows gives the pointer to the window in front, so what it reaches can be seen. It is asked for at once, so that
// what is pressed on it arrives.
void App::deskWidgetSeen(DeskWidget& widget) {
    RECT area{};
    HWND none{};
    if(GetWindowRect(widget.window,&area))
        if(const auto* cover=widgetCover(area,deskScale(widget.dpi),tracker.covers(),none))
            widget.seenUnder=cover->window;
    widget.hidden=false;
    requestDeskWidgets();
}

// No window is touched here: placing a widget again could take the desktop down with it while Windows shows it in
// front of the others. The last view stays on a hidden widget, and it is drawn at once when it is asked for again.
void App::checkDeskCover() {
    if(full)return; // None is asked for.
    bool changed=false;
    for(const auto& widget:widgetUi.deskWidgets)changed=markDeskWidget(*widget)||changed;
    if(changed)requestDeskWidgets();
}

void App::requestDeskWidgets() {
    if(plugins)plugins->setWidgets(askedWidgets<PluginWidgetRequest>(widgetUi.deskWidgets));
}

void App::paceDeskWidgets() {
    if(plugins)plugins->setWidgetSaving(cfg.widgetSaver&&(powerSaving.on()||layoutProfile(activeLayout).widgetSaver));
}

void App::placeDeskWidget(DeskWidget& widget,const PluginWidgetPlacement& placed,HWND owner) {
    if(widget.window&&GetWindow(widget.window,GW_OWNER)!=owner){
        endWidgetDrag(widget);
        DestroyWindow(widget.window);
        widget.window=nullptr;
    }
    if(!owner)return; // Explorer is not there; reconnect() tries again.
    // Without its display the widget is shown on the primary one; what is saved stays as it is.
    const auto display=widgetDisplay(placed.monitor,screen.rcWork);
    const UINT scale=std::max(1u,deskScale(display.dpi));
    const RECT spot=shownSpot(display.work,scale,placed);
    const auto* standIn=widget.builtIn()?draftOf(widget):nullptr;
    const RECT box=standIn?builtInSpot(standIn->kind,standIn->sized(),placed.monitor,placed.x,placed.y).box:widgetPixels(display.work,spot,scale);
    const bool rescaled=widget.dpi!=display.dpi;
    widget.dpi=display.dpi;
    widget.placedDpi=display.dpi?display.dpi:dpi;
    widget.placedWork=display.work;
    RECT before{};
    if(!widget.window){
        endWidgetDrag(widget); // A drag of a window that is gone ends with it.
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
            deskWidgetTitle(widget).c_str(),WS_POPUP,box.left,box.top,1,1,owner,nullptr,instance(),this);
        if(!widget.window){log(L"Widget window could not be created");return;}
        SetPropW(widget.window,deskWidgetProp,&widget);
        widget.shown.reset();
        widget.layout={};
    }
    GetWindowRect(widget.window,&before);
    if(!standIn)SetLayeredWindowAttributes(widget.window,0,static_cast<BYTE>(widgetUi.backdrop?255:std::clamp(cfg.widgetOpacity,35,100)*255/100),LWA_ALPHA); // Over windows their text would show through.
    // Below every other window the owner has; applications are above the owner itself. Above them all while
    // being arranged or looked at for a while.
    SetWindowPos(widget.window,widgetUi.toolbar||widgetUi.backdrop?HWND_TOPMOST:HWND_BOTTOM,box.left,box.top,static_cast<int>(width(box)),
        static_cast<int>(height(box)),SWP_NOACTIVATE);
    // The arranging bar stays above, so that a widget put over it does not take its buttons.
    if(widgetUi.toolbar)SetWindowPos(widgetUi.toolbar,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    if(standIn){
        // Its picture moves with it.
        if(rescaled||width(before)!=width(box)||height(before)!=height(box))paintBuiltInStandIn(widget);
        ShowWindow(widget.window,SW_SHOWNOACTIVATE);
        return;
    }
    crop(widget.window,static_cast<int>(width(box)),static_cast<int>(height(box)),dip(widgetRadius,scale));
    layoutDeskWidget(widget);
    // The class does not redraw by itself when the window shrinks, and the scale changes every part.
    if(rescaled||width(before)!=width(box)||height(before)!=height(box))InvalidateRect(widget.window,nullptr,FALSE);
    ShowWindow(widget.window,full?SW_HIDE:SW_SHOWNOACTIVATE);
}

void App::updateDeskWidgets() {
    if(!plugins||widgetUi.deskWidgets.empty())return;
    const auto statuses=plugins->status();
    for(const auto& widget:widgetUi.deskWidgets){
        if(!widget->window||widget->builtIn())continue;
        std::shared_ptr<const ViewNode> view;
        std::wstring failed;
        uint64_t answered=0;
        for(const auto& each:statuses){
            if(each.id!=widget->plugin)continue;
            // A new process has not been sent the inputs the old one was.
            if(each.generation!=widget->generation){widget->generation=each.generation;widget->sent=widget->reflected=0;}
            const bool recovering=each.state==PluginState::recovering;
            // One that is hidden is not needed and keeps what it showed; one in sight says what it waits for.
            const bool held=each.state==PluginState::idle&&each.hold!=PluginHold::none&&!widget->hidden;
            if(recovering||held||each.state==PluginState::failed)failed=widgetStopMessage(recovering,each.code,each.hold,
                each.phase==pluginStoppedPhase,each.restartLimited,each.error);
            for(const auto& state:each.widgets)if(state.id==widget->widget){view=state.view;answered=state.inputs;}
        }
        bool changed=false;
        if(!failed.empty()){
            changed=widget->message!=failed;
            widget->message=failed;
            widget->shown.reset();
            widget->view={};
            widget->layout={};
        }else if(view&&widgetViewDue(answered,widget->sent,view!=widget->shown,widget->reflected)){
            // What the user did stays on screen until a view drawn after it arrives, even an unchanged one.
            widget->reflected=answered;
            // A slider being dragged keeps the user's value: the plugin has not seen the latest one yet.
            const auto* dragged=widget->pressed.empty()?nullptr:viewPart(widget->view,widget->pressed);
            std::optional<double> kept;
            if(dragged&&dragged->type==ViewType::slider)kept=dragged->value;
            widget->shown=view;
            widget->view=*view;
            keepViewDrafts(widget->view,widget->drafts,widgetUi.field.widget==widget.get()?widgetUi.field.id:std::wstring{});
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
        useDeskWidget(*widget);
        if(changed)InvalidateRect(widget->window,nullptr,FALSE);
        if(changed&&widgetUi.field.widget==widget.get())placeWidgetField();
    }
    trimViewArtwork();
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
            if(self&&self->widgetUi.field.widget==widget)self->closeWidgetField();
        }
    }
    // A display added, removed or given another scale; display() only reaches the widgets when the desktop as a
    // whole changes its size. Moving a widget to another scale reports that scale too: it was placed for it.
    if(self&&(msg==WM_DISPLAYCHANGE||(msg==WM_DPICHANGED&&widget&&HIWORD(w)!=widget->placedDpi))){
        self->queueDeskPlacement(hwnd);return 0;
    }
    if(self&&widget&&msg==WM_SETTINGCHANGE&&w==SPI_SETWORKAREA){self->deskWorkAreaChanged(*widget);return 0;}
    if(self&&msg==WM_TIMER&&w==deskPlacementTimer){self->replaceDeskWidgets(hwnd);return 0;} // May destroy it.
    if(!self||!widget)return DefWindowProcW(hwnd,msg,w,l);
    if(msg==stackStepLater){
        const auto id=widget->stackId;
        self->cycleWidgetStack(id,static_cast<int>(l)); // May destroy it.
        return 0;
    }
    // Painting and hit testing the parts take the sizes of the widget's display. While arranging the pointer
    // moves the window instead, which must not happen under another scale.
    std::optional<DeskScale> scale;
    if(msg==WM_PAINT||(!self->widgetUi.toolbar&&(msg==WM_MOUSEMOVE||msg==WM_LBUTTONDOWN||msg==WM_LBUTTONUP)))
        scale.emplace(*self,*widget);
    return self->deskWidgetMessage(*widget,hwnd,msg,w,l);
}
} // namespace dx
