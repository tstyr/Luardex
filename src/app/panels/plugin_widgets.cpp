// The widgets of plugins on the desktop: one window each, owned by the window that holds the desktop icons, so
// that it takes clicks, stays behind every application window and survives "show desktop". Their views are
// painted here from the parts alone, without child controls, so that a click never takes the focus from the
// window the user is working in.
#include "app/app.h"
#include "app/display_area.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/plugin_reason.h"
#include "plugins/widget_idle.h"
#include "plugins/widget_place.h"
#include <windowsx.h>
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

// Where a widget is shown on its display, in DIP of the display's scale: one saved for a larger screen is made to fit.
RECT shownSpot(const RECT& work,UINT scale,const PluginWidgetPlacement& placed) {
    return keepWidgetInside(widgetRoom(work,scale),{placed.x,placed.y,placed.x+placed.width,placed.y+placed.height});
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

constexpr wchar_t stackCoverClass[]=L"DesktopExtension.WidgetStack";
constexpr UINT_PTR stackMarkTimer=0x5751;
constexpr UINT stackMarkTime=1200;     // Milliseconds for which the marks stay after another one has come to the front.
constexpr ULONGLONG stackCoverRetry=10000; // As long as a built-in widget waits for the desktop.
}

StackMembers App::stackMembers() const {
    StackMembers members;
    const auto add=[&](const auto& placed,const std::wstring& plugin,const std::wstring& widget){
        members.push_back({plugin,widget,placed.stackId,placed.stackOrder,placed.stackActive});
    };
    // One that cannot be shown must not hide the others behind it, so it does not count.
    const auto shows=[&](const std::wstring& plugin,const std::wstring& widget){
        return plugins&&!arrangingOff()&&std::find(cfg.plugins.begin(),cfg.plugins.end(),plugin)!=cfg.plugins.end()&&
            (!widgetUi.deskPlugins||declaredWidget(*widgetUi.deskPlugins,plugin,widget)||pluginNotFound(*widgetUi.deskPlugins,plugin));
    };
    if(widgetUi.toolbar){
        for(const auto& draft:widgetUi.draft)
            if(draft.visible&&(draft.plugin.empty()||shows(draft.plugin,draft.widget)))add(draft,draft.plugin,draft.widget);
    }else{
        if(!layoutProfile(activeLayout).hideWidgets)for(const auto& placed:cfg.widgets)if(placed.shown)add(placed,{},placed.id);
        for(const auto& placed:cfg.pluginWidgets)if(placed.visible&&shows(placed.plugin,placed.widget))add(placed,placed.plugin,placed.widget);
    }
    normalizeStacks(members);
    return members;
}

bool App::behindInStack(const StackMembers& members,const std::wstring& plugin,const std::wstring& widget) {
    const auto found=std::find_if(members.begin(),members.end(),
        [&](const StackMember& each){return each.plugin==plugin&&each.widget==widget;});
    return found!=members.end()&&!isStackMemberVisible(*found,members);
}

void App::noteStack(DeskWidget& widget,const StackMembers& members) {
    const auto found=std::find_if(members.begin(),members.end(),
        [&](const StackMember& each){return each.plugin==widget.plugin&&each.widget==widget.widget;});
    const auto info=found==members.end()?WidgetStackInfo{}:stackInfo(members,*found);
    if(info!=widget.stack&&widget.window)InvalidateRect(widget.window,nullptr,FALSE);
    widget.stack=info;
    widget.stackId=found==members.end()?std::wstring{}:found->stackId;
}

void App::keepStackMembers(const StackMembers& before,const StackMembers& after) {
    std::vector<std::wstring> changed; // The stacks. Only those are written: what is not seen now stays as it was saved.
    for(size_t i=0;i<after.size();++i)if(after[i]!=before[i])
        for(const auto& id:{before[i].stackId,after[i].stackId})if(!id.empty())changed.push_back(id);
    const auto touched=[&](const std::wstring& id){return !id.empty()&&std::find(changed.begin(),changed.end(),id)!=changed.end();};
    const auto keep=[&](auto& placed,const std::wstring& plugin,const std::wstring& widget){
        for(size_t i=0;i<after.size();++i)if(after[i].plugin==plugin&&after[i].widget==widget){
            // Also one that was left alone in a stack of that name, which does not count as one any more.
            if(!touched(after[i].stackId)&&!touched(before[i].stackId)&&!touched(placed.stackId))return;
            placed.stackId=after[i].stackId;placed.stackOrder=after[i].stackOrder;placed.stackActive=after[i].stackActive;
            return;
        }
        if(touched(placed.stackId))placed.stackActive=false; // It cannot be shown now, and is behind when it can again.
    };
    if(widgetUi.toolbar)for(auto& draft:widgetUi.draft)keep(draft,std::wstring(draft.plugin),std::wstring(draft.widget));
    else{
        for(auto& placed:cfg.widgets)keep(placed,{},placed.id);
        for(auto& placed:cfg.pluginWidgets)keep(placed,placed.plugin,placed.widget);
    }
}

void App::tidyStacks() {
    StackMembers all;
    for(const auto& each:cfg.widgets)all.push_back({{},each.id,each.stackId,each.stackOrder,each.stackActive});
    for(const auto& each:cfg.pluginWidgets)all.push_back({each.plugin,each.widget,each.stackId,each.stackOrder,each.stackActive});
    normalizeStacks(all);
    size_t at=0;
    const auto take=[&](auto& placed){
        placed.stackId=all[at].stackId;placed.stackOrder=all[at].stackOrder;placed.stackActive=all[at].stackActive;
        ++at;
    };
    for(auto& each:cfg.widgets)take(each);
    for(auto& each:cfg.pluginWidgets)take(each);
}

// Only the one that comes to the front is drawn and asked for; the one that was there rests from now on.
void App::cycleWidgetStack(const std::wstring& stackId,int by) {
    if(exiting)return;
    if(widgetUi.toolbar)endWidgetDrags();
    auto members=stackMembers();
    const auto before=members;
    if(!cycleStack(members,stackId,by))return;
    const auto front=std::find_if(members.begin(),members.end(),
        [&](const StackMember& each){return each.stackId==stackId&&each.stackActive;});
    if(front==members.end())return;
    if(widgetUi.toolbar){
        for(const auto& each:widgetUi.deskWidgets)draftOf(*each); // So that both states list every widget.
        const auto places=widgetPlaces();
        keepStackMembers(before,members);
        widgetUi.history.endRun();
        widgetUi.history.record(places,widgetPlaces());
        showStacksArranged({front->plugin,front->widget});
        return;
    }
    keepStackMembers(before,members);
    widgetUi.stackCycled=stackId;
    // The new one is there before the old one goes.
    if(front->plugin.empty())updateWidgets();
    syncDeskWidgets(); // Goes on to the built-in ones when they do not show this yet.
    HWND marked{};
    for(const auto& widget:widgetUi.deskWidgets)if(widget->stackId==stackId)marked=widget->window;
    for(const auto& cover:widgetUi.stackCovers)if(cover->stackId==stackId)marked=cover->window;
    if(!marked||!SetTimer(marked,stackMarkTimer,stackMarkTime,nullptr))widgetUi.stackCycled.clear();
    settingsChanged();
}

void App::turnStackWheel(HWND window,int delta) {
    // Posted: the window may go as another one comes to the front.
    if(const int steps=stackWheelSteps(widgetUi.stackWheel,delta))PostMessageW(window,stackStepLater,0,-steps);
}

void App::paintStackDots(HDC dc,const RECT& area,const WidgetStackInfo& stack,UINT scale) const {
    const auto marks=stackDots(area,stack.count,scale);
    if(marks.dots.empty())return;
    const auto c=palette();
    const bool plain=highContrast();
    ui::card(dc,marks.plate,static_cast<int>(width(marks.plate))/2,plain?c.base:ui::mix(c.base,c.text,.1),plain?c.text:c.line);
    for(size_t i=0;i<marks.dots.size();++i){
        const RECT& dot=marks.dots[i];
        const bool front=static_cast<int>(i)==stack.index;
        ui::card(dc,dot,std::max(1,static_cast<int>(width(dot))/2),front?c.text:plain?c.base:ui::mix(c.base,c.text,.38),
            plain?c.text:CLR_INVALID);
    }
}

void App::dropStackCovers() {
    for(const auto& cover:widgetUi.stackCovers)if(cover&&cover->window)DestroyWindow(cover->window); // Those that were taken out are empty.
    widgetUi.stackCovers.clear();
}

void App::syncStackCovers(const StackMembers& members) {
    std::vector<std::unique_ptr<StackCover>> next;
    for(const auto& member:members){
        if(!member.plugin.empty()||member.stackId.empty()||!member.stackActive)continue;
        const auto spot=widgets.spot(member.widget);
        if(!spot)continue; // The desktop did not take it.
        const auto old=std::find_if(widgetUi.stackCovers.begin(),widgetUi.stackCovers.end(),
            [&](const auto& cover){return cover&&cover->stackId==member.stackId;});
        auto cover=old!=widgetUi.stackCovers.end()?std::move(*old):std::make_unique<StackCover>();
        const auto stack=stackInfo(members,member);
        const bool marked=cover->over||widgetUi.stackCycled==member.stackId;
        bool stale=!EqualRect(&cover->box,&spot->box)||cover->dpi!=spot->dpi||cover->stack!=stack||cover->marked!=marked;
        cover->stackId=member.stackId;cover->box=spot->box;cover->dpi=spot->dpi;cover->stack=stack;
        if(!cover->window&&ticks()>=cover->retry){
            cover->retry=ticks()+stackCoverRetry;
            static bool classReady=false;
            if(!classReady){
                WNDCLASSW type{};
                type.hInstance=instance();
                type.lpszClassName=stackCoverClass;
                type.lpfnWndProc=stackCoverProc;
                type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
                classReady=RegisterClassW(&type)!=0;
            }
            const HWND owner=classReady?DesktopHost::icons():nullptr;
            if(owner)cover->window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_LAYERED,stackCoverClass,
                uiText(L"重ねたウィジェット").c_str(),WS_POPUP,spot->box.left,spot->box.top,1,1,owner,nullptr,instance(),this);
            if(!cover->window)log(L"The stack of widgets takes no wheel: no window over it");
            else SetWindowPos(cover->window,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            stale=true;
        }
        if(cover->window&&stale)paintStackCover(*cover);
        next.push_back(std::move(cover));
    }
    dropStackCovers();
    widgetUi.stackCovers=std::move(next);
}

// Almost clear: a pixel without any opacity would let the pointer through.
void App::paintStackCover(StackCover& cover) {
    SIZE size{static_cast<LONG>(width(cover.box)),static_cast<LONG>(height(cover.box))};
    ui::DibCanvas picture(size.cx,size.cy);
    if(!picture){log(L"The marks of a stack could not be drawn");return;}
    cover.marked=cover.over||widgetUi.stackCycled==cover.stackId;
    const RECT area{0,0,size.cx,size.cy};
    if(cover.marked&&!ui::paintTransparent(picture.pixels,size.cx,size.cy,
        [&](HDC dc,COLORREF){paintStackDots(dc,area,cover.stack,cover.dpi);}))log(L"The marks of a stack could not be drawn");
    const size_t count=static_cast<size_t>(size.cx)*static_cast<size_t>(size.cy);
    for(size_t i=0;i<count;++i)if(!(picture.pixels[i]>>24))picture.pixels[i]=1u<<24;
    POINT origin{},at{cover.box.left,cover.box.top};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if(!UpdateLayeredWindow(cover.window,nullptr,&at,&size,picture.dc,&origin,0,&blend,ULW_ALPHA))
        log(L"The marks of a stack could not be shown "+errorHex(HRESULT_FROM_WIN32(GetLastError())));
    ShowWindow(cover.window,SW_SHOWNOACTIVATE);
}

LRESULT CALLBACK App::stackCoverProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    StackCover* cover{};
    if(self)for(const auto& each:self->widgetUi.stackCovers)if(each&&each->window==hwnd)cover=each.get();
    if(!cover)return msg==WM_MOUSEACTIVATE?MA_NOACTIVATE:DefWindowProcW(hwnd,msg,w,l);
    const auto over=[&](bool on){
        if(cover->over==on)return;
        cover->over=on;
        if(cover->marked!=(on||self->widgetUi.stackCycled==cover->stackId))self->paintStackCover(*cover);
    };
    switch(msg){
    case WM_NCDESTROY:cover->window=nullptr;cover->over=false;break; // Explorer takes the windows it owns with it.
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_CLOSE:return 0;
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&track);
        over(true);
        return 0;
    }
    case WM_MOUSELEAVE:over(false);return 0;
    case WM_MOUSEWHEEL:self->turnStackWheel(hwnd,GET_WHEEL_DELTA_WPARAM(w));return 0;
    case WM_LBUTTONDOWN:{
        RECT client{};GetClientRect(hwnd,&client);
        if(const auto dot=stackDotAt(client,cover->stack.count,cover->dpi,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}))
            PostMessageW(hwnd,stackStepLater,0,*dot-cover->stack.index);
        return 0;
    }
    case WM_TIMER:
        if(w!=stackMarkTimer)break;
        KillTimer(hwnd,stackMarkTimer);
        if(self->widgetUi.stackCycled==cover->stackId)self->widgetUi.stackCycled.clear();
        if(cover->marked!=cover->over)self->paintStackCover(*cover);
        return 0;
    case stackStepLater:{
        const auto id=cover->stackId;
        self->cycleWidgetStack(id,static_cast<int>(l)); // May destroy the window.
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

// Every font the widgets are drawn with, each beside the height display() gives it, so that a member and its
// size cannot drift apart. Faces and weights are taken from the primary display's fonts.
std::array<App::DeskFontSlot,DeskFonts::count> App::deskFontTable() const {
    const auto table=std::to_array<DeskFontSlot>({
        {&App::font,typeStyle(1).size},{&App::bold,typeStyle(2).size},{&App::smallFont,typeStyle(0).size},
        {&App::heading,typeStyle(3).size},{&App::hero,typeStyle(4).size},{&App::plainHeading,typeStyle(3).size},
        {&App::headline,ui::type::headline.size},{&App::batteryFont,10},
        {&App::weatherTemperatureFont,typeStyle(5).size},{&App::mono,typeStyle(6).size},
        {&App::pluginIconFont,17},{&App::editFont,typeStyle(1).size}});
    static_assert(std::tuple_size_v<decltype(table)> ==DeskFonts::count,"Every slot needs a font and a size");
    return table;
}

// The faces and weights are those display() made for the primary display; only the heights differ.
const DeskFonts& App::fontsForDisplay(UINT monitorDpi) {
    const UINT scale=deskScale(monitorDpi);
    const auto table=deskFontTable();
    std::array<LOGFONTW,DeskFonts::count> from{};
    for(size_t i=0;i<DeskFonts::count;++i)
        if(const HFONT handle=this->*table[i].font)GetObjectW(handle,sizeof(from[i]),&from[i]);
    auto found=std::find_if(widgetUi.deskFonts.begin(),widgetUi.deskFonts.end(),[&](const auto& set){return set->scale==scale;});
    // Compared by what they are: a new font may be given the handle of a deleted one.
    if(found!=widgetUi.deskFonts.end()&&std::memcmp((*found)->from.data(),from.data(),sizeof(from))==0)return **found;
    auto made=std::make_unique<DeskFonts>();
    made->scale=scale;
    made->from=from;
    bool complete=true;
    for(size_t i=0;i<DeskFonts::count;++i){
        if(!(this->*table[i].font))continue;
        LOGFONTW wanted=from[i];
        wanted.lfHeight=-dip(table[i].size,scale);
        // How the text of an EDIT control is smoothed depends on its size, too.
        made->fonts[i]=table[i].font==&App::editFont?
            ui::createInputFont(from[i].lfFaceName,dip(table[i].size,scale),from[i].lfWeight):CreateFontIndirectW(&wanted);
        complete=complete&&made->fonts[i];
    }
    if(!complete)log(L"Widget fonts for another scale unavailable; the primary ones are used");
    if(found!=widgetUi.deskFonts.end()){*found=std::move(made);return **found;}
    widgetUi.deskFonts.push_back(std::move(made));
    return *widgetUi.deskFonts.back();
}

void App::dropUnusedDeskFonts() {
    std::erase_if(widgetUi.deskFonts,[&](const auto& set){
        return std::none_of(widgetUi.deskWidgets.begin(),widgetUi.deskWidgets.end(),
            [&](const auto& widget){return widget->dpi&&deskScale(widget->dpi)==set->scale;});
    });
}

App::DeskScale::DeskScale(App& owner,const DeskWidget& widget):app(owner),dpi(owner.dpi) {
    // The primary display, or one scaled like it: nothing changes at all.
    if(!widget.dpi||app.deskScale(widget.dpi)==app.deskScale(0))return;
    const auto& set=app.fontsForDisplay(widget.dpi);
    const auto table=app.deskFontTable();
    for(size_t i=0;i<DeskFonts::count;++i){
        fonts[i]=app.*table[i].font;
        if(set.fonts[i])app.*table[i].font=set.fonts[i];
    }
    app.dpi=widget.dpi;
    swapped=true;
}

App::DeskScale::~DeskScale() {
    if(!swapped)return;
    const auto table=app.deskFontTable();
    for(size_t i=0;i<DeskFonts::count;++i)app.*table[i].font=fonts[i];
    app.dpi=dpi;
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
    return widgetShieldActive(privacy,layoutProfile(activeLayout).privacyShield);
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
    const bool hidden=widgetHidden(cfg.widgetPause||layoutProfile(activeLayout).suspendHeavyPlugins,full,widgetUi.toolbar!=nullptr,widgetUi.field.widget==&widget,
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
    if(!standIn)SetLayeredWindowAttributes(widget.window,0,static_cast<BYTE>(std::clamp(cfg.widgetOpacity,35,100)*255/100),LWA_ALPHA);
    // Below every other window the owner has; applications are above the owner itself. Above them all while
    // being arranged.
    SetWindowPos(widget.window,widgetUi.toolbar?HWND_TOPMOST:HWND_BOTTOM,box.left,box.top,static_cast<int>(width(box)),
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

void App::layoutDeskWidget(DeskWidget& widget) {
    widget.layout={};
    if(!widget.window||!widget.shown)return;
    const DeskScale scale(*this,widget);
    RECT client{};
    GetClientRect(widget.window,&client);
    widget.layout=layoutPluginView(widget.view,std::max(0,static_cast<int>(width(client))-2*p(widgetPadding)),
        viewMetrics());
}

// The parts were measured with the fonts that display() has just replaced.
void App::layoutDeskWidgets() {
    for(const auto& widget:widgetUi.deskWidgets){
        if(!widget||!widget->window)continue;
        layoutDeskWidget(*widget);
        InvalidateRect(widget->window,nullptr,FALSE);
    }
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

bool App::giveDeskWidget(DeskWidget& widget,PluginPanelInput input) {
    std::vector<PluginPanelInput> inputs;
    if(widgetUi.field.widget==&widget)inputs=widgetUi.field.live.before(std::move(input));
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
        keepViewDrafts(widget.view,widget.drafts,widgetUi.field.widget==&widget?widgetUi.field.id:std::wstring{});
        layoutDeskWidget(widget);
        if(widget.window)InvalidateRect(widget.window,nullptr,FALSE);
    }
    return false;
}

void App::paintDeskWidget(DeskWidget& widget,HDC dc,const RECT& client) {
    const auto c=palette();
    const int pad=p(widgetPadding);
    ui::fill(dc,client,c.base);
    ui::widgetSurface(dc,client,p(widgetRadius),c.base,ui::widgetShade(c.base,lightTheme()),c.line,RGB(255,255,255),highContrast());
    const auto marks=[&]{
        if(widgetUi.toolbar)paintArrangeMarks(widget,dc,client);
        else if(widget.stack.count>1&&(widget.over||widgetUi.stackCycled==widget.stackId))
            paintStackDots(dc,client,widget.stack,deskScale(widget.dpi));
    };
    if(deskWidgetShielded(widget)){
        // In place of the view, and of a message too, which may quote the plugin.
        const int top=client.top+pad,mark=p(16),row=p(18);
        ui::icon(dc,Glyph::shield,symbolAt(pad,top+(row-mark)/2,mark),c.accent);
        ui::label(dc,uiText(L"プライバシー保護中"),{pad+mark+p(6),top,client.right-pad,top+row},bold,c.text,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        // Only where at least a line of it fits.
        if(const RECT body{pad,top+p(24),client.right-pad,client.bottom-pad};height(body)>=row)
            ui::label(dc,uiText(L"画面共有中は内容を非表示にしています"),body,font,c.quiet,DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX);
        marks();
        return;
    }
    if(!widget.message.empty()){
        const int top=client.top+pad,across=std::max(0,static_cast<int>(width(client))-2*pad);
        const auto notice=widgetNotice(widget.name,widget.message,across,
            std::max(0,static_cast<int>(height(client))-2*pad-p(24)),
            [&](std::wstring_view text){return ui::textWidth(text,smallFont);},
            [&](std::wstring_view text){return static_cast<int>(ui::textSize(text,font,std::max(1,across)).cy);});
        ui::label(dc,notice.title,{pad,top,client.right-pad,top+p(18)},smallFont,notice.body.empty()?c.text:c.quiet,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
        if(!notice.body.empty())ui::label(dc,notice.body,{pad,top+p(24),client.right-pad,client.bottom-pad},font,c.text,
            DT_WORDBREAK|DT_END_ELLIPSIS);
        marks();
        return;
    }
    drawViewLayout(dc,widget.layout,{pad,pad},widget.pressed,widget.hover);
    marks();
}

void App::drawViewLayout(HDC dc,const ViewLayout& layout,POINT origin,std::wstring_view pressed,std::wstring_view hover) {
    const auto c=palette();
    const auto sizes=viewMetrics();
    for(const auto& part:layout.parts){
        const auto& node=*part.node;
        RECT box=part.box;
        OffsetRect(&box,origin.x,origin.y);
        ViewPartState state;
        state.corner=appearanceEdit.cardCorner?cardCorner():ui::innerRadius(ui::widgetRadius,widgetPadding); // Both curves have one centre.
        state.pressed=!node.id.empty()&&node.id==pressed;
        state.hover=!node.id.empty()&&node.id==hover&&!node.disabled;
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
            // Only a preview keeps a line for the rows left out (ViewMetrics::listMore).
            const int left=static_cast<int>(node.entries.size())-sizes.listRows;
            if(left>0&&box.bottom>top)
                ui::label(dc,L"ほか "+std::to_wstring(left)+L" 行",{box.left,top,box.right,box.bottom},smallFont,
                    c.quiet,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        }else drawViewPart(dc,node,box,state);
    }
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

LRESULT App::deskWidgetMessage(DeskWidget& widget,HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(widget.builtIn()&&msg==WM_PAINT){ // Asked for as of the others, when another one is selected.
        ValidateRect(hwnd,nullptr);
        paintBuiltInStandIn(widget);
        return 0;
    }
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
    if(widgetUi.toolbar&&(msg==WM_SETCURSOR||msg==WM_CAPTURECHANGED||(msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)))
        return arrangeDeskWidget(widget,hwnd,msg,w,l);
    if(widget.hidden&&msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST)deskWidgetSeen(widget); // Before it is handled.
    // Behind the privacy shield nothing of the view is pointed at, pressed or given to the plugin. The stack it may
    // be in is turned as ever.
    const bool shielded=deskWidgetShielded(widget);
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
        if(!widget.over){
            widget.over=true;
            if(widget.stack.count>1)InvalidateRect(hwnd,nullptr,FALSE); // The marks come.
        }
        if(shielded)return 0;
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
        if(!widget.hover.empty()||widget.stack.count>1){widget.hover.clear();InvalidateRect(hwnd,nullptr,FALSE);}
        widget.over=false;
        return 0;
    case WM_MOUSEWHEEL:
        if(widget.stack.count<2)break;
        turnStackWheel(hwnd,GET_WHEEL_DELTA_WPARAM(w));
        return 0;
    case WM_TIMER:
        if(w!=stackMarkTimer)break;
        KillTimer(hwnd,stackMarkTimer);
        if(widgetUi.stackCycled==widget.stackId)widgetUi.stackCycled.clear();
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    case WM_LBUTTONDOWN:{
        if(widget.stack.count>1){
            RECT client{};GetClientRect(hwnd,&client);
            if(const auto dot=stackDotAt(client,widget.stack.count,deskScale(widget.dpi),{GET_X_LPARAM(l),GET_Y_LPARAM(l)})){
                PostMessageW(hwnd,stackStepLater,0,*dot-widget.stack.index);
                return 0;
            }
        }
        const auto* under=shielded?nullptr:viewHit(widget.layout,at);
        if(!under&&!widgetUi.field.window)return 0;
        SetCapture(hwnd); // Beside the parts, too: an open field closes once it is lost.
        if(!under)return 0;
        widget.pressed=under->node->id;
        if(under->node->type==ViewType::slider)slide(*under);
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    }
    case WM_LBUTTONUP:{
        const auto pressed=std::exchange(widget.pressed,{});
        if(GetCapture()==hwnd)ReleaseCapture(); // Asks an open field to close, before another one is asked to open.
        const auto* under=shielded?nullptr:viewHit(widget.layout,at);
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
        // A widget does not become active, which would close the field. Not before the press is over: closing changes
        // the active window, and that would take the capture away. Posted, so that the press is handled first.
        if(widgetUi.field.window)PostMessageW(widgetUi.field.window,WM_CLOSE,0,0);
        if(!widget.pressed.empty()){widget.pressed.clear();InvalidateRect(hwnd,nullptr,FALSE);}
        return 0;
    case openWidgetFieldLater:{
        const auto* node=viewPart(widget.view,std::exchange(widget.wanted,{}));
        if(node&&node->type==ViewType::field&&!node->disabled&&!widgetUi.toolbar&&!full&&!shielded)openWidgetField(widget,*node);
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
} // namespace dx
