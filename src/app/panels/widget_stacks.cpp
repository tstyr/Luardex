// Widgets that lie on top of each other on the desktop: which one is in front, going through them, the marks that say
// so, and putting them together or apart while the widgets are arranged.
#include "app/app.h"
#include "app/panels/plugin_widgets.h"
#include "desktop/widget_stack_group.h"
#include "plugins/widget_place.h"
#include <windowsx.h>
#include <limits>

namespace dx {
namespace {
constexpr wchar_t stackCoverClass[]=L"DesktopExtension.WidgetStack";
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
    const bool mediaActive=!snapshot.media.title.empty()||!snapshot.media.app.empty();
    std::vector<std::unique_ptr<StackCover>> next;
    for(const auto& member:members){
        if(!member.plugin.empty())continue;
        const auto placed=std::find_if(cfg.widgets.begin(),cfg.widgets.end(),
            [&](const WidgetPlacement& each){return each.id==member.widget;});
        const bool isMedia=placed!=cfg.widgets.end()&&placed->kind==BuiltInWidget::media;
        const auto stack=member.stackId.empty()?WidgetStackInfo{}:stackInfo(members,member);
        const bool isStack=!member.stackId.empty()&&member.stackActive&&stack.count>1;
        if(!isStack&&(!isMedia||!mediaActive))continue;
        if(!member.stackId.empty()&&!member.stackActive)continue;
        const auto spot=widgets.spot(member.widget);
        if(!spot)continue; // The desktop did not take it.
        const auto old=std::find_if(widgetUi.stackCovers.begin(),widgetUi.stackCovers.end(),
            [&](const auto& cover){return cover&&cover->widgetId==member.widget;});
        auto cover=old!=widgetUi.stackCovers.end()?std::move(*old):std::make_unique<StackCover>();
        const WidgetSize mediaSize=isMedia?placed->sized():WidgetSize::standard;
        const bool mediaCover=isMedia&&placed->mediaCover;
        const bool marked=isStack&&(cover->over||widgetUi.stackCycled==member.stackId);
        bool stale=!EqualRect(&cover->box,&spot->box)||cover->dpi!=spot->dpi||cover->stack!=stack||cover->marked!=marked||
            cover->media!=isMedia||cover->mediaActive!=(isMedia&&mediaActive)||cover->mediaSize!=mediaSize||
            cover->mediaCover!=mediaCover;
        cover->stackId=isStack?member.stackId:std::wstring{};cover->widgetId=member.widget;
        cover->box=spot->box;cover->dpi=spot->dpi;cover->stack=isStack?stack:WidgetStackInfo{};
        cover->media=isMedia;cover->mediaActive=isMedia&&mediaActive;cover->mediaSize=mediaSize;cover->mediaCover=mediaCover;
        if(!cover->mediaActive)cover->hoveredButton=0;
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
                uiText(isStack?L"重ねたウィジェット":L"メディアウィジェット").c_str(),WS_POPUP,spot->box.left,spot->box.top,1,1,owner,nullptr,instance(),this);
            if(!cover->window)log(L"The widget cover could not be created");
            else SetWindowPos(cover->window,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            stale=true;
        }
        if(cover->window&&stale)paintStackCover(*cover);
        next.push_back(std::move(cover));
    }
    dropStackCovers();
    widgetUi.stackCovers=std::move(next);
}

// Almost clear: a pixel without any opacity would let the pointer through. For a standalone media widget only
// the transport buttons catch the pointer, leaving the rest transparent to the desktop.
void App::paintStackCover(StackCover& cover) {
    SIZE size{static_cast<LONG>(width(cover.box)),static_cast<LONG>(height(cover.box))};
    ui::DibCanvas picture(size.cx,size.cy);
    if(!picture){log(L"The marks of a stack could not be drawn");return;}
    const bool hasStack=cover.stack.count>1;
    cover.marked=hasStack&&(cover.over||widgetUi.stackCycled==cover.stackId);
    const RECT area{0,0,size.cx,size.cy};
    const auto buttons=cover.media&&cover.mediaActive?mediaWidgetButtons(cover.mediaSize,true,cover.mediaCover):std::vector<MediaWidgetButton>{};
    const bool drawHover=cover.hoveredButton!=0&&std::any_of(buttons.begin(),buttons.end(),
        [&](const MediaWidgetButton& each){return each.command==cover.hoveredButton;});
    if((cover.marked||drawHover)&&!ui::paintTransparent(picture.pixels,size.cx,size.cy,[&](HDC dc,COLORREF){
        if(cover.marked)paintStackDots(dc,area,cover.stack,cover.dpi);
        if(drawHover){
            const auto c=palette();
            const COLORREF ring=highContrast()?c.text:c.focus;
            for(const auto& btn:buttons)if(btn.command==cover.hoveredButton){
                RECT box{dip(btn.area.left,cover.dpi),dip(btn.area.top,cover.dpi),
                    dip(btn.area.right,cover.dpi),dip(btn.area.bottom,cover.dpi)};
                ui::card(dc,box,std::max(1,static_cast<int>(height(box))/2),CLR_INVALID,ring);
            }
        }
    }))log(L"The marks of a stack could not be drawn");
    if(hasStack){
        const size_t count=static_cast<size_t>(size.cx)*static_cast<size_t>(size.cy);
        for(size_t i=0;i<count;++i)if(!(picture.pixels[i]>>24))picture.pixels[i]=1u<<24;
    }else for(const auto& btn:buttons){
        const LONG x0=std::clamp<LONG>(dip(btn.area.left,cover.dpi),0,size.cx);
        const LONG y0=std::clamp<LONG>(dip(btn.area.top,cover.dpi),0,size.cy);
        const LONG x1=std::clamp<LONG>(dip(btn.area.right,cover.dpi),0,size.cx);
        const LONG y1=std::clamp<LONG>(dip(btn.area.bottom,cover.dpi),0,size.cy);
        for(LONG y=y0;y<y1;++y)for(LONG x=x0;x<x1;++x){
            auto& pixel=picture.pixels[static_cast<size_t>(y)*static_cast<size_t>(size.cx)+static_cast<size_t>(x)];
            if(!(pixel>>24))pixel=1u<<24;
        }
    }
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
    const auto mediaButtonAt=[&](POINT pt)->int{
        if(!cover->media||!cover->mediaActive)return 0;
        const auto& media=self->snapshot.media;
        for(const auto& btn:mediaWidgetButtons(cover->mediaSize,true,cover->mediaCover)){
            const bool usable=btn.command==2?media.previous:btn.command==3?media.next:media.toggle;
            if(!usable)continue;
            const RECT box{dip(btn.area.left,cover->dpi),dip(btn.area.top,cover->dpi),
                dip(btn.area.right,cover->dpi),dip(btn.area.bottom,cover->dpi)};
            if(PtInRect(&box,pt))return btn.command;
        }
        return 0;
    };
    const auto over=[&](bool on,int hovered){
        if(cover->over==on&&cover->hoveredButton==hovered)return;
        const bool buttonChanged=cover->hoveredButton!=hovered;
        cover->over=on;
        cover->hoveredButton=hovered;
        const bool wantMark=cover->stack.count>1&&(on||self->widgetUi.stackCycled==cover->stackId);
        if(buttonChanged||cover->marked!=wantMark)self->paintStackCover(*cover);
    };
    switch(msg){
    case WM_NCDESTROY:cover->window=nullptr;cover->over=false;cover->hoveredButton=0;break; // Explorer takes the windows it owns with it.
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_CLOSE:return 0;
    case WM_SETCURSOR:
        if(LOWORD(l)==HTCLIENT&&cover->hoveredButton){SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;}
        break;
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&track);
        over(true,mediaButtonAt({GET_X_LPARAM(l),GET_Y_LPARAM(l)}));
        return 0;
    }
    case WM_MOUSELEAVE:over(false,0);return 0;
    case WM_MOUSEWHEEL:if(cover->stack.count>1)self->turnStackWheel(hwnd,GET_WHEEL_DELTA_WPARAM(w));return 0;
    case WM_LBUTTONDOWN:{
        const POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        RECT client{};GetClientRect(hwnd,&client);
        if(cover->stack.count>1)if(const auto dot=stackDotAt(client,cover->stack.count,cover->dpi,pt)){
            PostMessageW(hwnd,stackStepLater,0,*dot-cover->stack.index);
            return 0;
        }
        if(const int cmd=mediaButtonAt(pt);cmd&&self->services)self->services->transport(cmd);
        return 0;
    }
    case WM_TIMER:
        if(w!=stackMarkTimer)break;
        KillTimer(hwnd,stackMarkTimer);
        if(self->widgetUi.stackCycled==cover->stackId)self->widgetUi.stackCycled.clear();
        if(cover->marked!=(cover->stack.count>1&&cover->over))self->paintStackCover(*cover);
        return 0;
    case stackStepLater:{
        const auto id=cover->stackId;
        self->cycleWidgetStack(id,static_cast<int>(l)); // May destroy the window.
        return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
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
} // namespace dx
