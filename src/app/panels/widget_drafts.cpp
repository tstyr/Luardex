// The places of the widgets that are being tried out while they are arranged: taken from the settings, added, copied and
// taken away, changed as one step, undone and put back. The settings keep the old ones until they are confirmed.
#include "app/app.h"
#include "plugins/widget_place.h"

namespace dx {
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
            draft->mediaLeftAlign=placed.mediaLeftAlign;draft->mediaShowAlbum=placed.mediaShowAlbum;
            draft->mediaCover=placed.mediaCover;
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
        constexpr const wchar_t* names[builtInWidgetCount]{L"日付・時計",L"天気",L"システム情報",L"メディア"};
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
    const auto picture=drawWidget(builtInStyle(draft->kind,draft->sized(),draft->look(),widget.dpi?widget.dpi:dpi),size,
        widgetContent(draft->kind,draft->sized(),builtInContent(draft->kind,draft->sized(),draft->mediaLeftAlign,draft->mediaShowAlbum,draft->mediaCover)));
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

WidgetPlaces App::widgetPlaces() const {
    WidgetPlaces places;
    for(const auto& each:widgetUi.draft)
        places.push_back({each.plugin,each.widget,each.monitor,each.x,each.y,each.width,each.height,each.automatic,each.size,each.style,each.opacity,each.visible,
            each.stackId,each.stackOrder,each.stackActive,each.mediaLeftAlign,each.mediaShowAlbum,each.mediaCover});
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
            draft.mediaLeftAlign=place.mediaLeftAlign;draft.mediaShowAlbum=place.mediaShowAlbum;
            draft.mediaCover=place.mediaCover;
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
} // namespace dx
