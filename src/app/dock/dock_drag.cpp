// Where the buttons of the Dock stand: dragging one to another place, the slide of the others, and the pinned apps.
#include "app/app.h"
#include "app/saved_apps.h"

namespace dx {
double App::dockSlideOffset(size_t button) const {
    if(!dockUi.slideStarted||button>=dockUi.slide.size())return 0.0;
    return dockUi.slide[button]*dockSlideRemaining(static_cast<double>(motionSince(dockUi.slideStarted)),ui::dockReorderDuration);
}
// Where a button is drawn, in slots from the first one: in its own slot, plus a running slide, or, while an
// app is dragged, the pointer's place for that app and the room made by the others.
double App::dockButtonSlot(size_t button) const {
    if(dockUi.dragActive&&dockUi.dragVisual){
        if(static_cast<int>(button)==dockUi.dragItem)return dockUi.dragPos;
        return static_cast<double>(button)+(button<dockUi.shift.size()?dockUi.shift[button]:0.0);
    }
    return static_cast<double>(button)+dockSlideOffset(button);
}
void App::placeDockButton(size_t button) {
    if(button>=dockChildren.size())return;
    const int slot=dockUi.slot,h=height(dockRect);
    const int x=p(11)+static_cast<int>(std::lround(dockButtonSlot(button)*slot));
    // The dragged app stays on top of the ones it passes.
    const bool lifted=dockUi.dragActive&&dockUi.dragVisual&&static_cast<int>(button)==dockUi.dragItem;
    SetWindowPos(dockChildren[button],lifted?HWND_TOP:nullptr,x,p(3),slot,h-p(7),SWP_NOACTIVATE|(lifted?0:SWP_NOZORDER));
}
void App::placeDockButtons() {
    for(size_t i=0;i<dockChildren.size();++i)placeDockButton(i);
    // What the raised button shows of its neighbours depends on where they are, so it paints again.
    if(dockUi.lifted>0&&static_cast<size_t>(dockUi.lifted)<dockChildren.size())
        InvalidateRect(dockChildren[dockUi.lifted],nullptr,FALSE);
}
// The last slot the dragged app may take: a pinned app can only be moved among the pinned ones.
int App::dockDragLimit() const {
    const int count=static_cast<int>(dockItems.size());
    const bool pinned=dockUi.dragItem>0&&dockUi.dragItem<=count&&dockPinned(dockItems[dockUi.dragItem-1].exe);
    return std::max(1,pinned?dockPinnedCount():count);
}
// The slot under the middle of the dragged app.
int App::dockDragInsertion() const {
    return std::clamp(static_cast<int>(std::lround(dockUi.dragPos)),1,dockDragLimit());
}
void App::beginDockDrag(HWND grabbed) {
    dockUi.dragVisual=dockMotionEnabled()&&!full&&dockUi.slot>0&&dockUi.dragItem>0&&
        static_cast<size_t>(dockUi.dragItem)<dockChildren.size();
    if(!dockUi.dragVisual)return;
    RECT bounds{};
    GetWindowRect(grabbed,&bounds);
    dockUi.dragGrab=dockUi.dragOrigin.x-bounds.left;
    // A slide that is still running goes on from where the buttons are drawn.
    dockUi.shift.assign(dockChildren.size(),0.0);
    for(size_t i=0;i<dockUi.shift.size();++i)dockUi.shift[i]=dockSlideOffset(i);
    dockUi.slide.clear();dockUi.slideStarted=0;
    dockUi.dragFrame=ticks();
    dockUi.lifted=dockUi.dragItem;
    SetTimer(bar,dockTimer,10,nullptr);
}
void App::moveDockDrag() {
    if(!dockUi.dragVisual||dockUi.dragItem<=0)return;
    POINT cursor{};
    GetCursorPos(&cursor);
    dockUi.dragPos=std::clamp(static_cast<double>(cursor.x-dockUi.dragGrab-dockRect.left-p(11))/std::max(1,dockUi.slot),
        1.0,static_cast<double>(dockDragLimit()));
    placeDockButton(static_cast<size_t>(dockUi.dragItem));
}
// Ends a drag and returns the slot the app was dropped in, or -1 outside the Dock. The buttons then slide on
// from where they are drawn, to their places or back.
int App::endDockDrag() {
    int insertion=-1;
    POINT cursor{};
    if(dockUi.dragActive&&GetCursorPos(&cursor)&&PtInRect(&dockRect,cursor)){
        const int count=static_cast<int>(dockItems.size());
        insertion=dockUi.dragVisual?dockDragInsertion():
            std::clamp(static_cast<int>((cursor.x-dockRect.left-p(11))/std::max(1,dockUi.slot)),0,count);
    }
    if(dockUi.dragVisual){
        bool moving=false;
        dockUi.slide.assign(dockChildren.size(),0.0);
        for(size_t i=0;i<dockUi.slide.size();++i){
            dockUi.slide[i]=dockButtonSlot(i)-static_cast<double>(i);
            moving=moving||std::abs(dockUi.slide[i])>1e-3;
        }
        dockUi.slideStarted=moving?ticks():0;
        if(!moving)dockUi.slide.clear();
        else SetTimer(bar,dockTimer,10,nullptr);
    }
    dockUi.dragActive=false;
    dockUi.dragVisual=false;
    dockUi.shift.clear();
    return insertion;
}

bool App::dockPinned(const std::wstring& exe) const {
    return std::any_of(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,exe);});
}
// Pinned apps come first, so they are the leading run of items.
int App::dockPinnedCount() const {
    int count=0;
    while(static_cast<size_t>(count)<dockItems.size()&&dockPinned(dockItems[count].exe))++count;
    return count;
}
void App::reorderDock(int from,int to) {
    if(from<=0||to<=0||from==to||static_cast<size_t>(std::max(from,to))>dockItems.size())return;
    const auto source=dockItems[from-1].exe,destination=dockItems[to-1].exe;
    if(!dockPinned(source)&&!dockPinned(destination)){
        // Apps that are not pinned keep their order while they run, so this needs no saving.
        std::vector<std::wstring> order;
        for(const auto& item:dockItems)order.push_back(item.exe);
        const auto moved=order[from-1];
        order.erase(order.begin()+(from-1));
        order.insert(order.begin()+(to-1),moved);
        dockUi.order=std::move(order);
        refreshWindows();
        return;
    }
    auto pinned=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,source);});
    if(pinned!=cfg.pins.end())cfg.pins.erase(pinned);
    if(cfg.pins.size()>=24)return;
    auto insert=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,destination);});
    if(insert!=cfg.pins.end()&&from<to)++insert;
    cfg.pins.insert(insert,source);
    settingsChanged();refreshWindows();
}
} // namespace dx
