// Arranging the widgets on screen, those of plugins and the built-in ones, for which others stand in meanwhile: they
// come above the windows, are dragged to move and by their lower right corner to resize, and a small bar undoes, keeps or cancels the result. They line up with each other and
// with the screen, or with a grid; Alt leaves them where they are put. Nothing reaches the plugins while
// arranging.

#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "plugins/widget_place.h"
#include <windowsx.h>

namespace dx {
namespace {
constexpr wchar_t toolbarClass[]=L"DesktopExtension.WidgetToolbar";
constexpr wchar_t guideClass[]=L"DesktopExtension.WidgetGuide";
constexpr int arrangeKeep=1,arrangeCancel=2,arrangeReset=3,arrangeUndo=4,arrangeRedo=5,arrangeLook=6;
constexpr int cornerSize=24,toolbarWide=664,toolbarHigh=96; // DIP.
// The buttons of the bar, from the left.
constexpr std::pair<int,const wchar_t*> arrangeButtons[]{{arrangeUndo,L"元に戻す"},{arrangeRedo,L"やり直す"},{arrangeLook,L"編集・追加"},
    {arrangeKeep,L"確定"},{arrangeCancel,L"キャンセル"},{arrangeReset,L"既定に戻す"}};
}

// The entry being arranged, taken from the settings on first use.
WidgetDraft* App::draftOf(const DeskWidget& widget) {
    const auto same=[&](const PluginWidgetPlacement& each){
        return each.plugin==widget.plugin&&each.widget==widget.widget;
    };
    const auto found=std::find_if(widgetUi.draft.begin(),widgetUi.draft.end(),same);
    if(found!=widgetUi.draft.end())return &*found;
    const auto kept=std::find_if(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),same);
    if(kept==cfg.pluginWidgets.end())return nullptr;
    widgetUi.draft.push_back({*kept});
    return &widgetUi.draft.back();
}

const PluginWidgetPlacement& App::shownPlacement(const PluginWidgetPlacement& placed) const {
    if(widgetUi.toolbar)
        for(const auto& each:widgetUi.draft)if(each.plugin==placed.plugin&&each.widget==placed.widget)return each;
    return placed;
}

bool App::arrangingOff() const {
    return safe||exercise||!reviewAssets.empty()||layoutProfile(activeLayout).hideWidgets;
}

void App::measureBuiltInDraft(WidgetDraft& draft) const {
    // Their pixels leave out the interface scale of the settings, which the places are counted with.
    const SIZE size=builtInWidgetSize(draft.kind,draft.sized(),96);
    draft.width=MulDiv(size.cx,100,cfg.uiScale);draft.height=MulDiv(size.cy,100,cfg.uiScale);
}

void App::sizeBuiltInDraft(WidgetDraft& draft,WidgetSize size) const {
    if(size!=draft.sized())draft.size=widgetSizeNames[static_cast<size_t>(size)]; // A name not known here is kept.
    measureBuiltInDraft(draft);
}

void App::takeInWidgets() {
    // One that the settings window took away or switched while this goes on follows it.
    std::erase_if(widgetUi.draft,[&](const WidgetDraft& draft){
        return draft.kept&&!draft.plugin.empty()&&std::none_of(cfg.pluginWidgets.begin(),cfg.pluginWidgets.end(),
            [&](const auto& placed){return placed.plugin==draft.plugin&&placed.widget==draft.widget;});
    });
    const auto follow=[](WidgetDraft& draft,bool shown){
        if(!draft.kept||draft.shownThere!=shown)draft.visible=shown;
        draft.kept=true;draft.shownThere=shown;
    };
    for(const auto& placed:cfg.pluginWidgets){
        auto* draft=draftNamed(placed.plugin,placed.widget);
        if(!draft)draft=&widgetUi.draft.emplace_back(WidgetDraft{placed});
        follow(*draft,placed.visible);
    }
    for(const auto& placed:cfg.widgets){
        auto* draft=draftNamed({},placed.id);
        if(!draft){
            draft=&widgetUi.draft.emplace_back();
            draft->widget=placed.id;draft->monitor=placed.monitor;draft->x=placed.x;draft->y=placed.y;
            draft->automatic=placed.automatic;draft->corner=placed.corner;draft->kind=placed.kind;
            draft->size=placed.size;draft->style=placed.style;draft->opacity=placed.opacity;
            draft->stackId=placed.stackId;draft->stackOrder=placed.stackOrder;draft->stackActive=placed.stackActive;
        }
        follow(*draft,placed.shown);
    }
}

void App::draftBuiltInWidgets() {
    std::vector<WidgetTile> tiles;
    std::vector<WidgetDraft*> stacked;
    for(size_t kind=0;kind<builtInWidgetCount;++kind)for(auto& draft:widgetUi.draft){
        if(!draft.plugin.empty()||!draft.visible||static_cast<size_t>(draft.kind)!=kind)continue;
        measureBuiltInDraft(draft);
        if(draft.automatic){tiles.push_back({draft.kind,draft.corner,draft.sized()});stacked.push_back(&draft);}
    }
    const auto boxes=stackWidgets(screen.rcMonitor,dpi,tiles);
    for(size_t i=0;i<stacked.size();++i){
        const POINT at=widgetDip(screen.rcWork,{boxes[i].left,boxes[i].top},std::max(1u,deskScale(0)));
        stacked[i]->monitor.clear();stacked[i]->x=at.x;stacked[i]->y=at.y;
    }
}

void App::syncBuiltInStandIns(std::vector<std::unique_ptr<DeskWidget>>& next,HWND owner) {
    draftBuiltInWidgets();
    const auto members=stackMembers();
    for(const auto& draft:std::vector<WidgetDraft>(widgetUi.draft)){
        if(!draft.plugin.empty()||!draft.visible||behindInStack(members,{},draft.widget))continue;
        const auto old=std::find_if(widgetUi.deskWidgets.begin(),widgetUi.deskWidgets.end(),
            [&](const auto& widget){return widget&&widget->builtIn()&&widget->widget==draft.widget;});
        auto widget=old!=widgetUi.deskWidgets.end()?std::move(*old):std::make_unique<DeskWidget>();
        widget->widget=draft.widget;
        constexpr const wchar_t* names[builtInWidgetCount]{L"日付・時計",L"天気",L"システム情報"};
        widget->name=uiText(names[static_cast<size_t>(draft.kind)]);
        noteStack(*widget,members);
        placeDeskWidget(*widget,draft,owner);
        next.push_back(std::move(widget));
    }
}

WidgetDraft* App::draftNamed(const std::wstring& plugin,const std::wstring& widget) {
    const auto found=std::find_if(widgetUi.draft.begin(),widgetUi.draft.end(),
        [&](const WidgetDraft& each){return each.plugin==plugin&&each.widget==widget;});
    return found==widgetUi.draft.end()?nullptr:&*found;
}

std::vector<PluginWidgetPlacement> App::arrangedPluginWidgets() const {
    auto listed=cfg.pluginWidgets;
    if(!widgetUi.toolbar)return listed;
    for(const auto& draft:widgetUi.draft){
        if(draft.plugin.empty())continue;
        const auto found=std::find_if(listed.begin(),listed.end(),
            [&](const auto& placed){return placed.plugin==draft.plugin&&placed.widget==draft.widget;});
        if(found==listed.end()){listed.push_back(draft);continue;}
        const auto settings=std::move(found->settings); // Those can be saved meanwhile.
        *found=draft;
        found->settings=settings;
    }
    return listed;
}

std::vector<PluginWidgetPlacement> App::shownDrafts() const {
    std::vector<PluginWidgetPlacement> shown;
    for(const auto& draft:widgetUi.draft)if(draft.visible)shown.push_back(draft);
    return shown;
}

std::wstring App::freeDraftId(BuiltInWidget kind) const {
    auto taken=cfg.widgets;
    for(const auto& draft:widgetUi.draft)if(draft.plugin.empty())taken.emplace_back().id=draft.widget;
    return newWidgetId(taken,kind);
}

bool App::roomForWidget(bool builtIn) const {
    const auto used=std::count_if(widgetUi.draft.begin(),widgetUi.draft.end(),
        [&](const WidgetDraft& each){return each.plugin.empty()==builtIn&&(each.visible||(builtIn&&each.kept));});
    return static_cast<size_t>(used)<(builtIn?builtInPlacementLimit:pluginPlacementLimit);
}

void App::showWidgetDraft(const std::wstring& plugin,const std::wstring& widget,bool shown) {
    endWidgetDrags();
    auto* draft=draftNamed(plugin,widget);
    if(!widgetUi.toolbar||!draft)return;
    const auto before=widgetPlaces(); // Lists it already, as one that is not there.
    if(!shown)leaveWidgetStack({plugin,widget}); // The next one comes to the front.
    draft->visible=shown;
    draftBuiltInWidgets(); // Those of its corner make room, or close up.
    widgetUi.history.endRun();
    widgetUi.history.record(before,widgetPlaces());
    syncDeskWidgets();
    if(!widgetUi.toolbar)return;
    for(size_t i=0;shown&&i<widgetUi.deskWidgets.size();++i)
        if(widgetUi.deskWidgets[i]->plugin==plugin&&widgetUi.deskWidgets[i]->widget==widget)selectWidget(i);
    updateWidgetHistoryButtons();
}

void App::addBuiltInWidget(BuiltInWidget kind) {
    commitWidgetFields();
    // One that is there but not shown comes back as it was.
    for(const auto& draft:widgetUi.draft)if(draft.plugin.empty()&&draft.kind==kind&&!draft.visible){
        showWidgetDraft({},std::wstring(draft.widget),true);
        return;
    }
    if(!roomForWidget(true))return;
    WidgetDraft added;
    added.widget=freeDraftId(kind);added.kind=kind;added.visible=false;
    added.size=widgetSizeNames[0];added.style=widgetStyleNames[0];added.corner=widgetCornerRight;
    measureBuiltInDraft(added);
    const POINT spot=defaultWidgetSpot({added.width,added.height},shownDrafts());
    added.x=spot.x;added.y=spot.y;
    widgetUi.draft.push_back(added);
    showWidgetDraft({},added.widget,true);
}

void App::addPluginWidget(const std::wstring& plugin,const std::wstring& widget) {
    commitWidgetFields();
    if(!roomForWidget(false))return;
    if(!draftNamed(plugin,widget)){
        if(!widgetUi.deskPlugins)return;
        for(const auto& found:*widgetUi.deskPlugins)if(found.manifest&&found.manifest->id==plugin)
            if(const auto* declared=found.manifest->widget(widget)){
                const POINT spot=defaultWidgetSpot({declared->width,declared->height},shownDrafts());
                widgetUi.draft.push_back({{plugin,widget,{},spot.x,spot.y,declared->width,declared->height,false,{}}});
                break;
            }
    }
    showWidgetDraft(plugin,widget,true);
}

void App::duplicateWidget() {
    commitWidgetFields();
    const auto* widget=selectedWidget();
    const auto* draft=widget&&widget->builtIn()?draftOf(*widget):nullptr;
    if(!draft||!roomForWidget(true))return;
    WidgetDraft copy=*draft;
    copy.widget=freeDraftId(copy.kind);
    copy.automatic=copy.visible=copy.kept=copy.shownThere=false;
    clearStack(copy); // Beside it, and not one more in its stack.
    if(copy.monitor.empty()){
        const POINT spot=defaultWidgetSpot({copy.width,copy.height},shownDrafts());
        copy.x=spot.x;copy.y=spot.y;
    }else{copy.x+=widgetGrid;copy.y+=widgetGrid;} // Beside it; the display keeps it inside.
    widgetUi.draft.push_back(copy);
    showWidgetDraft({},copy.widget,true);
}

void App::removeWidget() {
    if(const auto* widget=selectedWidget())showWidgetDraft(std::wstring(widget->plugin),std::wstring(widget->widget),false);
}

std::vector<AddableWidget> App::addableWidgets() {
    std::vector<AddableWidget> found;
    if(!plugins||arrangingOff())return found;
    if(!widgetUi.deskPlugins)widgetUi.deskPlugins=discoverPlugins(pluginFolder());
    for(const auto& each:*widgetUi.deskPlugins){
        if(!each.manifest||std::find(cfg.plugins.begin(),cfg.plugins.end(),each.manifest->id)==cfg.plugins.end())continue;
        for(const auto& declared:each.manifest->widgets){
            const auto* draft=draftNamed(each.manifest->id,declared.id);
            if(!draft||!draft->visible)found.push_back({each.manifest->id,declared.id,declared.name+L"（"+each.manifest->name+L"）"});
        }
    }
    return found;
}

// The picture of the widget itself, with the marks over it. What is clear still takes the pointer.
void App::paintBuiltInStandIn(DeskWidget& widget) {
    const auto* draft=draftOf(widget);
    RECT client{};
    if(!draft||!widget.window||!GetClientRect(widget.window,&client)||IsRectEmpty(&client))return;
    SIZE size{static_cast<LONG>(width(client)),static_cast<LONG>(height(client))};
    const auto picture=drawWidget(builtInStyle(draft->kind,draft->sized(),draft->look(),widget.dpi?widget.dpi:dpi),size,widgetContent(draft->kind,draft->sized(),builtInContent(draft->kind,draft->sized())));
    ui::DibCanvas marks(size.cx,size.cy);
    if(!picture||!marks){log(L"Widget to arrange could not be drawn");return;}
    const DeskScale scale(*this,widget);
    if(!ui::paintTransparent(marks.pixels,size.cx,size.cy,[&](HDC dc,COLORREF){paintArrangeMarks(widget,dc,client);})){
        log(L"Marks of the arranged widget could not be drawn");
        return;
    }
    const DWORD opacity=contrast?100:static_cast<DWORD>(std::clamp(draft->opacity,35,100));
    for(LONG i=0;i<size.cx*size.cy;++i){
        const DWORD under=picture->pixels[i],over=marks.pixels[i],left=255-(over>>24);
        const auto channel=[&](int shift){return ((over>>shift&255)+(under>>shift&255)*opacity/100*left/255)<<shift;};
        const DWORD mixed=channel(24)|channel(16)|channel(8)|channel(0);
        picture->pixels[i]=mixed>>24?mixed:1u<<24;
    }
    POINT origin{};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    if(!UpdateLayeredWindow(widget.window,nullptr,nullptr,&size,picture->dc,&origin,0,&blend,ULW_ALPHA))
        log(L"Widget to arrange could not be shown "+errorHex(HRESULT_FROM_WIN32(GetLastError())));
}

void App::startWidgetArrange() {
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

WidgetPlaces App::widgetPlaces() const {
    WidgetPlaces places;
    for(const auto& each:widgetUi.draft)
        places.push_back({each.plugin,each.widget,each.monitor,each.x,each.y,each.width,each.height,each.automatic,each.size,each.style,each.opacity,each.visible,
            each.stackId,each.stackOrder,each.stackActive});
    return places;
}

void App::stepWidgetHistory(bool redo) {
    if(!widgetUi.toolbar)return;
    endWidgetDrags();
    auto places=widgetPlaces();
    if(!(redo?widgetUi.history.redo(places):widgetUi.history.undo(places)))return;
    // A widget that the settings lost meanwhile is not brought back. One added since then was not there yet.
    for(auto& draft:widgetUi.draft)
        if(!draft.kept&&std::none_of(places.begin(),places.end(),
            [&](const auto& place){return place.plugin==draft.plugin&&place.widget==draft.widget;}))draft.visible=false;
    for(auto& draft:widgetUi.draft)
        for(const auto& place:places)if(place.plugin==draft.plugin&&place.widget==draft.widget){
            draft.monitor=place.monitor;draft.x=place.x;draft.y=place.y;
            draft.width=place.width;draft.height=place.height;
            draft.automatic=place.automatic;draft.size=place.size;draft.style=place.style;draft.opacity=place.opacity;
            draft.visible=place.visible;
            draft.stackId=place.stackId;draft.stackOrder=place.stackOrder;draft.stackActive=place.stackActive;
        }
    syncDeskWidgets(); // Which of them there are, and what the plugins draw.
    if(!widgetUi.toolbar)return;
    hideWidgetGuides();
    updateWidgetHistoryButtons();
}

void App::placeWidgetDrafts() {
    for(const auto& widget:widgetUi.deskWidgets){
        if(!widget->window)continue;
        if(const auto* placed=draftOf(*widget))placeDeskWidget(*widget,WidgetDraft(*placed),GetWindow(widget->window,GW_OWNER));
        InvalidateRect(widget->window,nullptr,FALSE);
    }
}

void App::changeWidgetDraft(const std::function<void(WidgetDraft&)>& change,const std::wstring& run) {
    auto* widget=selectedWidget();
    if(!widgetUi.toolbar||!widget)return;
    endWidgetDrags();
    for(const auto& each:widgetUi.deskWidgets)draftOf(*each); // So that both states list every widget.
    const auto before=widgetPlaces();
    bool restacked=false;
    if(auto* draft=draftOf(*widget)){
        const WidgetDraft old=*draft;
        change(*draft);
        if(draft->automatic&&!draft->stackId.empty()){ // To a corner, where it stands on its own.
            leaveWidgetStack({widget->plugin,widget->widget});
            restacked=true;
        }else followStack(*draft,draft->width!=old.width||draft->height!=old.height||draft->size!=old.size);
    }
    draftBuiltInWidgets(); // Those of a corner make room for another size.
    if(widget->builtIn()&&!restacked)placeWidgetDrafts();
    else syncDeskWidgets(); // The plugin draws it as it is now.
    if(!widgetUi.toolbar)return;
    if(run.empty())widgetUi.history.endRun();
    widgetUi.history.record(before,widgetPlaces(),run);
    hideWidgetGuides();
    updateWidgetHistoryButtons();
}

void App::selectWidget(size_t which) {
    commitWidgetFields(); // They are of the one before.
    widgetUi.selected=which;
    for(const auto& widget:widgetUi.deskWidgets)if(widget->window)InvalidateRect(widget->window,nullptr,FALSE);
    updateWidgetPanel();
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
    // The built-in widgets. While arranging, those that stand in for them are among the others.
    if(!widgetUi.toolbar)for(const auto& built:widgets.areas())keepOff(built);
    // The bar covers the top of the work area unless it reserves it.
    if(RECT box{};bar&&GetWindowRect(bar,&box))keepOff(box);
    return freeWidgetSpot(work,size,taken);
}

// Every widget on screen goes back to its declared size, down from the top right.
void App::resetWidgetPlaces() {
    endWidgetDrags();
    for(const auto& widget:widgetUi.deskWidgets)draftOf(*widget); // So that both states list the same widgets.
    const auto before=widgetPlaces();
    const auto* chosen=selectedWidget();
    const WidgetKey select=chosen?WidgetKey{chosen->plugin,chosen->widget}:WidgetKey{};
    if(std::any_of(widgetUi.draft.begin(),widgetUi.draft.end(),[](const auto& draft){return !draft.stackId.empty();})){
        for(auto& draft:widgetUi.draft)clearStack(draft);
        showStacksArranged(select); // Those that were behind have to be there, too.
        if(!widgetUi.toolbar)return;
    }
    std::vector<PluginWidgetPlacement> placedSoFar;
    // The built-in ones go back to their corners and the standard size first; the others keep off them.
    for(auto& draft:widgetUi.draft)if(draft.plugin.empty()&&draft.visible){draft.automatic=true;sizeBuiltInDraft(draft,WidgetSize::standard);}
    draftBuiltInWidgets();
    for(const auto& widget:widgetUi.deskWidgets)if(widget->builtIn())if(const auto* placed=draftOf(*widget)){
        placedSoFar.push_back(*placed);
        if(widget->window)placeDeskWidget(*widget,WidgetDraft(*placed),GetWindow(widget->window,GW_OWNER));
    }
    for(const auto& widget:widgetUi.deskWidgets){
        auto* placed=draftOf(*widget);
        if(!placed||widget->builtIn()||!widgetUi.deskPlugins)continue;
        for(const auto& found:*widgetUi.deskPlugins)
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
    widgetUi.history.endRun();
    widgetUi.history.record(before,widgetPlaces());
    hideWidgetGuides();
    updateWidgetHistoryButtons();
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

// What the dragged widget lies on so far that it is meant to be put on it: the one it covers most.
WidgetKey App::stackDropUnder(const DeskWidget& dragged) const {
    WidgetKey found;
    RECT box{},other{};
    long long most=0;
    if(!dragged.window||!GetWindowRect(dragged.window,&box))return found;
    for(const auto& widget:widgetUi.deskWidgets){
        if(widget.get()==&dragged||!widget->window||!GetWindowRect(widget->window,&other)||!shouldGroupIntoStack(box,other))continue;
        if(const auto shared=widgetOverlap(box,other);shared>most){most=shared;found={widget->plugin,widget->widget};}
    }
    return found;
}

void App::markStackDrop(const WidgetKey& target) {
    if(target==widgetUi.stackDrop)return;
    const auto before=std::exchange(widgetUi.stackDrop,target);
    for(const auto& widget:widgetUi.deskWidgets){
        if(!widget)continue; // Taken out while the widgets are placed anew.
        const WidgetKey key{widget->plugin,widget->widget};
        if(widget->window&&(key==before||key==target))InvalidateRect(widget->window,nullptr,FALSE);
    }
}

void App::adoptStackPlace(WidgetDraft& draft,const WidgetDraft& front,bool sized) const {
    draft.automatic=false;
    draft.monitor=front.monitor;draft.x=front.x;draft.y=front.y;
    if(!sized)return;
    if(draft.plugin.empty()){ // The nearest of its sizes, which leave out the interface scale.
        sizeBuiltInDraft(draft,nearestWidgetSize(draft.kind,{MulDiv(front.width,cfg.uiScale,100),MulDiv(front.height,cfg.uiScale,100)}));
        return;
    }
    // The view of a plugin is not squeezed into as low a box as that of the standard CPU and RAM.
    constexpr int lowest=96;
    draft.width=std::clamp(front.width,widgetNarrowest,widgetLargest);
    if(front.height>=lowest)draft.height=std::min(front.height,widgetLargest);
}

void App::followStack(const WidgetDraft& front,bool sized) {
    if(front.stackId.empty())return;
    for(auto& draft:widgetUi.draft)if(&draft!=&front&&draft.stackId==front.stackId)adoptStackPlace(draft,front,sized);
}

// A whole stack goes on top of the other one, with the one that is seen of it in front.
bool App::stackOnto(const WidgetKey& moved,const WidgetKey& onto) {
    auto members=stackMembers();
    const auto before=members;
    const auto indexOf=[&](const WidgetKey& key){
        return static_cast<size_t>(std::find_if(members.begin(),members.end(),
            [&](const StackMember& each){return each.plugin==key.first&&each.widget==key.second;})-members.begin());
    };
    const size_t from=indexOf(moved),to=indexOf(onto);
    if(from==members.size()||to==members.size()||from==to)return false;
    auto joining=stackSequence(members,members[from].stackId);
    std::erase(joining,from);
    joining.push_back(from);
    bool joined=false;
    for(const size_t each:joining)joined=joinStack(members,each,to)||joined;
    if(!joined)return false;
    // A new stack may get the name of one whose widgets cannot be shown now. They are not of this one.
    if(before[to].stackId.empty())for(auto& draft:widgetUi.draft)if(draft.stackId==members[to].stackId)clearStack(draft);
    keepStackMembers(before,members);
    auto* front=draftNamed(onto.first,onto.second);
    if(!front)return false;
    leaveWidgetCorner(*front,widgetUi.draft); // What stands in a corner stays there, but no longer moves with it.
    for(const size_t each:joining)if(auto* draft=draftNamed(members[each].plugin,members[each].widget)){
        leaveWidgetCorner(*draft,widgetUi.draft);
        adoptStackPlace(*draft,*front,true);
    }
    return true;
}

void App::leaveWidgetStack(const WidgetKey& leaving) {
    auto* draft=draftNamed(leaving.first,leaving.second);
    if(!draft||draft->stackId.empty())return;
    auto members=stackMembers();
    const auto before=members;
    for(size_t i=0;i<members.size();++i)if(members[i].plugin==leaving.first&&members[i].widget==leaving.second){
        if(leaveStack(members,i))keepStackMembers(before,members);
        break;
    }
    clearStack(*draft); // Also of one that cannot be shown.
}

void App::showStacksArranged(const WidgetKey& select) {
    syncDeskWidgets(); // Which of them there are, and what the plugins draw.
    if(!widgetUi.toolbar)return;
    for(size_t i=0;i<widgetUi.deskWidgets.size();++i)
        if(widgetUi.deskWidgets[i]->plugin==select.first&&widgetUi.deskWidgets[i]->widget==select.second){selectWidget(i);break;}
    hideWidgetGuides();
    updateWidgetHistoryButtons();
}

WidgetKey App::nearestOther() const {
    WidgetKey found;
    RECT box{},other{};
    if(widgetUi.selected>=widgetUi.deskWidgets.size())return found;
    const auto& selected=widgetUi.deskWidgets[widgetUi.selected];
    if(!selected->window||!GetWindowRect(selected->window,&box))return found;
    long long least=std::numeric_limits<long long>::max();
    for(const auto& widget:widgetUi.deskWidgets){
        if(widget==selected||!widget->window||!GetWindowRect(widget->window,&other))continue;
        const long long across=static_cast<long long>(box.left)+box.right-other.left-other.right,
            down=static_cast<long long>(box.top)+box.bottom-other.top-other.bottom,away=across*across+down*down;
        if(away<least){least=away;found={widget->plugin,widget->widget};}
    }
    return found;
}

void App::stackOnNearest() {
    commitWidgetFields();
    endWidgetDrags();
    const auto* widget=selectedWidget();
    const auto onto=nearestOther();
    if(!widgetUi.toolbar||!widget||onto==WidgetKey{})return;
    const WidgetKey moved{widget->plugin,widget->widget};
    for(const auto& each:widgetUi.deskWidgets)draftOf(*each); // So that both states list every widget.
    const auto before=widgetPlaces();
    if(!stackOnto(moved,onto))return;
    widgetUi.history.endRun();
    widgetUi.history.record(before,widgetPlaces());
    showStacksArranged(moved);
}

// Each stands on its own again. The one that is seen keeps the place, and the others go where there is room.
void App::dissolveWidgetStack() {
    commitWidgetFields();
    endWidgetDrags();
    const auto* widget=selectedWidget();
    const auto* front=widget?draftOf(*widget):nullptr;
    if(!widgetUi.toolbar||!front||front->stackId.empty())return;
    const auto id=front->stackId;
    const WidgetKey select{widget->plugin,widget->widget};
    for(const auto& each:widgetUi.deskWidgets)draftOf(*each); // So that both states list every widget.
    const auto before=widgetPlaces();
    std::vector<WidgetKey> parting;
    for(auto& draft:widgetUi.draft)if(draft.stackId==id){
        clearStack(draft);
        if(WidgetKey{draft.plugin,draft.widget}!=select)parting.push_back({draft.plugin,draft.widget});
    }
    int step=0;
    for(const auto& key:parting)if(auto* draft=draftNamed(key.first,key.second)){
        if(!draft->monitor.empty()){ // Beside it; the display keeps it inside.
            ++step;
            draft->x+=step*widgetGrid;draft->y+=step*widgetGrid;
            continue;
        }
        std::vector<PluginWidgetPlacement> others;
        for(const auto& each:widgetUi.draft)if(each.visible&&std::addressof(each)!=draft)others.push_back(each);
        const POINT spot=defaultWidgetSpot({draft->width,draft->height},others);
        draft->x=spot.x;draft->y=spot.y;
    }
    widgetUi.history.endRun();
    widgetUi.history.record(before,widgetPlaces());
    showStacksArranged(select);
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
