// Showing and hiding the Dock, and its room in the work area.
#include "app/app.h"
#include "app/display_area.h"

namespace dx {
void App::layoutDockIndicator() {
    if(!dockIndicator)return;
    if(!cfg.dockIndicator||full||layoutProfile(activeLayout).hideDock||exiting||IsRectEmpty(&dockRect)){
        if(IsWindowVisible(dockIndicator))ShowWindow(dockIndicator,SW_HIDE);
        dockIndicatorBounds={};
        return;
    }
    const auto bounds=dockIndicatorRect(screen.rcMonitor,dockRect.bottom+p(8),p(72),p(4),p(2));
    if(EqualRect(&bounds,&dockIndicatorBounds)&&IsWindowVisible(dockIndicator))return;
    const int w=width(bounds),h=height(bounds);
    if(w!=width(dockIndicatorBounds)||h!=height(dockIndicatorBounds))crop(dockIndicator,w,h,h/2);
    if(SetWindowPos(dockIndicator,HWND_TOPMOST,bounds.left,bounds.top,w,h,
        SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_SHOWWINDOW))dockIndicatorBounds=bounds;
}
void App::refreshDockVisibility() {
    if(!dock||!bar)return;
    // With room reserved, maximized windows end above the Dock, so they do not collapse it.
    bool overlap=tracker.overlaps(dockRect,dynamicDockSpace());
    if(overlap!=dockUi.overlap)log(overlap?L"Dock overlap":L"Dock clear");
    dockUi.overlap=overlap;
    const bool hidden=full||layoutProfile(activeLayout).hideDock;
    dockPresence=dockState({hidden,dockAlways(),dockUi.overlap,dockUi.forced,dockUi.menuOpen||(tool&&toolType==Tool::apps)});
    const bool show=dockVisible(dockPresence);
    if(show!=dockUi.shown){
        dockUi.shown=show;
        if(show){
            if(!IsWindowVisible(dock)){
                // Moved before it is shown: the first time it still stands where it was laid out.
                dockUi.offset=dockHiddenOffset();
                SetWindowPos(dock,nullptr,dockRect.left,dockRect.top+static_cast<int>(std::lround(dockUi.offset)),0,0,
                    SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
            }
            ShowWindow(dock,SW_SHOWNOACTIVATE);
            layoutDock();
            // Painted below the edge, so that none of the movement passes during the painting.
            RedrawWindow(dock,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
        } else hoverDock(-1);
        const double target=show?0.0:static_cast<double>(dockHiddenOffset());
        if(dockMotionEnabled()&&!hidden)startDockMove(target);
        else{dockUi.to=target;finishDockMove();}
        log(show?L"Dock shown":L"Dock hidden");
    }
    if(!full&&((!hidden&&dockUi.overlap&&!dockAlways())||panel!=Panel::closed))
        SetTimer(bar,edgeTimer,dockUi.edgePace=dockEdgePace,nullptr);
    else {KillTimer(bar,edgeTimer);dockUi.edgePace=0;dockUi.edgeSince=0;dockUi.forced=false;}
    updateDockSpace();
    layoutDockIndicator();
}
// Far enough down for the shadow to leave the screen too, so that hiding the window removes nothing visible.
int App::dockHiddenOffset() const { return p(dockHeight)+p(dockMargin)+p(dockFringe); }
void App::startDockMove(double to) {
    dockUi.from=dockUi.offset;dockUi.to=to;
    dockUi.moveStarted=std::chrono::steady_clock::now();
    scheduleFrame();
    if(!frameArmed)finishDockMove();
}
void App::animateDockMove() {
    if(!dockUi.moveStarted)return;
    const std::chrono::duration<double,std::milli> age=std::chrono::steady_clock::now()-*dockUi.moveStarted;
    // Rising takes the show duration, sinking the dismiss one. The debug replay sinks a shown Dock.
    const double progress=age.count()*motionSpeed/(dockUi.to<dockUi.from?ui::dockDuration:ui::dockDismissDuration);
    if(progress>=1.){finishDockMove();return;}
    dockUi.offset=std::lerp(dockUi.from,dockUi.to,ui::ease(progress));
    placeDock();
}
void App::finishDockMove() {
    dockUi.moveStarted.reset();
    dockUi.offset=dockUi.to;
    if(dockUi.shown)placeDock();
    else{ShowWindow(dock,SW_HIDE);dockSurface.hide();}
}
// Moves the Dock and the material behind it to the current offset. Neither changes otherwise, so nothing is drawn.
void App::placeDock() {
    RECT bounds=dockRect;
    OffsetRect(&bounds,0,static_cast<int>(std::lround(dockUi.offset)));
    SetWindowPos(dock,nullptr,bounds.left,bounds.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
    if(dockGlass&&!dockSurface.present(bounds,255))syncSurface(dock);
}
LONG App::dockEdge() const {
    return dockBottomEdge(screen.rcMonitor,screen.rcWork,shellHidden,
        dockRegistered?std::optional<LONG>(dockReserved.bottom):std::nullopt);
}
// Changes the reservation only once the Dock has settled: never per animation frame, during a window drag
// or while a full-screen app is in front.
void App::updateDockSpace() {
    if(!bar||exiting)return;
    if(!dynamicDockSpace()){
        dockSpace.reset();KillTimer(bar,dockSpaceTimer);
        if(dockRegistered){unreserveDock();layoutDock();}
        return;
    }
    const auto wanted=dockSpaceWanted(dockPresence);
    if(!wanted){dockSpace.reset();KillTimer(bar,dockSpaceTimer);return;}
    // Either button, so that swapped mouse buttons count as a drag too.
    const bool busy=dockUi.moveStarted.has_value()||((GetAsyncKeyState(VK_LBUTTON)|GetAsyncKeyState(VK_RBUTTON))&0x8000)!=0;
    if(dockSpace.update(*wanted,dockRegistered,busy,ticks())){
        if(*wanted)reserveDock();else unreserveDock();
        layoutDock();
    }
    if(dockSpace.pending())SetTimer(bar,dockSpaceTimer,120,nullptr);
    else KillTimer(bar,dockSpaceTimer);
}
void App::applyDockSpace() {
    dockSpaceFailed=false;
    refreshDockVisibility();
}
} // namespace dx
