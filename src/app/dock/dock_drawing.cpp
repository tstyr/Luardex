// How the Dock is drawn, and how a button rises under the pointer.
#include "app/app.h"

namespace dx {
namespace {
constexpr int dockPreviewDelay=280;

double dockMagnification(int at,int hover) {
    return at==hover?1.0:0.0;
}
}

void App::drawDock(HDC dc,RECT rect) {
    fill(dc,rect,dockGlass?paintKey:palette().base);
    if(!dockGlass)rounded(dc,rect,p(24),palette().line,true);
}
bool App::dockMotionEnabled() const { return animationsEnabled(); }
void App::updateDockHover() {
    int at=-1;
    POINT point{};
    if(!exiting&&dockUi.shown&&!dockUi.menuOpen&&GetCursorPos(&point)){
        const auto hit=WindowFromPoint(point);
        if(hit&&(hit==dock||GetParent(hit)==dock||dockSurface.isInputWindow(hit))){
            // Not ChildWindowFromPointEx: the see-through part of an item counts as outside the Dock there.
            if(const auto child=childAt(dock,point)){
                const int slot=GetDlgCtrlID(child)-dockId;
                if(slot>=0&&static_cast<size_t>(slot)<dockChildren.size()&&dockChildren[slot]==child)
                    at=slot;
            }
        }
    }
    RECT bounds{}, anchor{};
    if (!IsRectEmpty(&dockUi.previewHeld) && dockUi.hovered >= 0 &&
        static_cast<size_t>(dockUi.hovered) < dockChildren.size() &&
        GetWindowRect(preview, &bounds) && GetWindowRect(dockChildren[dockUi.hovered], &anchor))
        dockUi.previewHeld = dockPreviewHeld(dockUi.previewHeld, bounds, anchor.top, point);
    if (at < 0 && (overDockPreview(point) || pressingDockPreview())) return;
    if (reachingDockPreview(at, point)) return;
    hoverDock(at);
}
void App::hoverDock(int at) {
    if(at==dockUi.hovered)return;
    closePreview();
    const auto old=dockUi.hovered;
    dockUi.hovered=at;
    if(old>=0)InvalidateRect(dockChildren[old],nullptr,FALSE);
    if(at>=0){
        InvalidateRect(dockChildren[at],nullptr,FALSE);
        dockUi.previewDue=ticks()+dockPreviewDelay;
        SetTimer(bar,dockPreviewTimer,dockPreviewDelay,nullptr);
    }
    if(dockUi.magnification.size()!=dockChildren.size())dockUi.magnification.assign(dockChildren.size(),0);
    if(full||!dockMotionEnabled()){
        dockUi.magnificationStarted=0;
        for(size_t i=0;i<dockUi.magnification.size();++i){
            const auto target=dockMagnification(static_cast<int>(i),at);
            if(dockUi.magnification[i]==target)continue;
            dockUi.magnification[i]=target;
            InvalidateRect(dockChildren[i],nullptr,FALSE);
        }
        return;
    }
    if(at>=0){
        // A new hover keeps only its own icon enlarged during the transition.
        for(size_t i=0;i<dockUi.magnification.size();++i){
            if(i==static_cast<size_t>(at)||dockUi.magnification[i]==0)continue;
            dockUi.magnification[i]=0;
            InvalidateRect(dockChildren[i],nullptr,FALSE);
        }
    }
    dockUi.magnificationFrom=dockUi.magnification;
    dockUi.magnificationStarted=ticks();
    SetTimer(bar,dockTimer,10,nullptr);
}
void App::animateDock() {
    const FrameScope probe{*this};
    const auto now=ticks();
    if(dockUi.magnificationStarted){
        const auto age=motionSince(dockUi.magnificationStarted);
        const auto blend=ui::ease(static_cast<double>(age)/ui::hoverDuration);
        for(size_t i=0;i<dockUi.magnification.size()&&i<dockChildren.size();++i){
            const double ending=dockMagnification(static_cast<int>(i),dockUi.hovered);
            const auto value=dockUi.magnificationFrom[i]+(ending-dockUi.magnificationFrom[i])*blend;
            if(std::abs(value-dockUi.magnification[i])>.009||(age>=ui::hoverDuration&&value!=dockUi.magnification[i])){
                dockUi.magnification[i]=value;InvalidateRect(dockChildren[i],nullptr,FALSE);
            }
        }
        if(age>=ui::hoverDuration)dockUi.magnificationStarted=0;
    }
    if(dockUi.dragActive&&dockUi.dragVisual){
        // The buttons in between ease aside, whatever the frame rate.
        const double blend=1.0-std::exp(-static_cast<double>(now-dockUi.dragFrame)*motionSpeed/ui::dockMakeWayMs);
        dockUi.dragFrame=now;
        const int insertion=dockDragInsertion();
        for(size_t i=1;i<dockUi.shift.size();++i){
            const double target=dockMakeWay(static_cast<int>(i),dockUi.dragItem,insertion);
            dockUi.shift[i]=std::abs(target-dockUi.shift[i])<.002?target:dockUi.shift[i]+(target-dockUi.shift[i])*blend;
        }
        placeDockButtons();
    }else if(dockUi.slideStarted){
        if(motionSince(dockUi.slideStarted)>=static_cast<ULONGLONG>(ui::dockReorderDuration)){
            // Placed once more without the offsets, so that the buttons end exactly on their slots.
            dockUi.slideStarted=0;dockUi.slide.clear();
        }
        placeDockButtons();
    }
    if(!dockUi.magnificationStarted&&!dockUi.slideStarted&&!(dockUi.dragActive&&dockUi.dragVisual))
        KillTimer(bar,dockTimer);
}

// The raised button covers parts of its neighbours. Every button paints on one keyed surface, so the key
// colour it fills with would cut holes in them: it draws the covered parts again, and then itself.
void App::paintDockBeneath(const ButtonPaint& paint) {
    const auto at=paint.id-dockId;
    RECT own{};
    if(at<0||static_cast<size_t>(at)>=dockChildren.size()||!GetWindowRect(dockChildren[at],&own))return;
    for(size_t other=0;other<dockChildren.size();++other){
        RECT area{},shared{};
        if(static_cast<int>(other)==at||!GetWindowRect(dockChildren[other],&area)||!IntersectRect(&shared,&own,&area))continue;
        const int saved=SaveDC(paint.dc);
        IntersectClipRect(paint.dc,shared.left-own.left,shared.top-own.top,shared.right-own.left,shared.bottom-own.top);
        SetViewportOrgEx(paint.dc,area.left-own.left,area.top-own.top,nullptr);
        auto beneath=paint;
        beneath.rect={0,0,width(area),height(area)};
        beneath.id=dockId+static_cast<int>(other);
        beneath.hover=false;
        drawDockButton(beneath);
        RestoreDC(paint.dc,saved);
    }
}

void App::drawDockButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto isHover=paint.hover;
    const auto at=id-dockId;
    if(at>0&&at==dockUi.lifted)paintDockBeneath(paint);
    const auto scale=at>=0&&static_cast<size_t>(at)<dockUi.magnification.size()?dockUi.magnification[at]:0.0;
    const int size=std::clamp(p(ui::dockIcon)+static_cast<int>(std::lround(p(ui::dockIconHover-ui::dockIcon)*scale)),p(14),std::max(p(14),width(r)-p(3)));
    const int mid=width(r)/2,bottom=height(r)-p(2);
    if(at==0){
        const int box=std::min(p(38),width(r)-p(3));
        const int centerY=height(r)/2-p(3);
        ui::card(dc,symbolAt(mid-box/2,centerY-box/2,box),p(ui::groupRadius),isHover?c.hover:c.card,c.line);
        const int glyph=std::min(p(20),box);
        ui::icon(dc,Glyph::grid,symbolAt(mid-glyph/2,centerY-glyph/2,glyph),c.accent);
    }else if(at>0&&static_cast<size_t>(at)<=dockItems.size()){
        const auto& app=dockItems[at-1];
        const auto iconArea=symbolAt((width(r)-size)/2,(height(r)-size)/2-p(3),size);
        const auto* image=dockImages.find(app.exe);
        if(!image||!DockImages::draw(dc,iconArea,*image))paint.centered(Glyph::apps,p(21),c.quiet);
        const bool running=!app.windows.empty();
        const bool front=std::find(app.windows.begin(),app.windows.end(),dockForeground)!=app.windows.end();
        if(running)ui::card(dc,{mid-p(front?6:2),bottom-p(4),mid+p(front?6:2),bottom},p(2),front?c.accent:c.quiet);
    }
}
} // namespace dx
