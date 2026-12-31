#include "app/app.h"
#include "app/tool/launcher_trace.h"

// The movement of the launcher that covers the screen: pictures of its pages on a stage above the window.
namespace dx {
namespace {
constexpr double slideWithin=.0004; // Of a page: under a pixel on any screen.
}

bool App::openScreenStage() {
    if(!tool||!IsWindowVisible(tool)||!gridMotionEnabled())return false;
    if(launcherUi.screenStage.active())return true;
    if(launcherUi.screenStage.open(tool,toolFinal))return true;
    static bool reported;
    if(!std::exchange(reported,true))log(L"Launcher motion stage unavailable; changing directly");
    return false;
}

// ---- Pages that slide ----

// Every page of the strip has its picture; a page that left the strip gives its picture up.
bool App::syncPageSlide() {
    auto& slide=launcherUi.pageSlide;
    for(auto layer=slide.layers.begin();layer!=slide.layers.end();){
        if(slide.strip.slotOf(layer->first)>=0){++layer;continue;}
        launcherUi.screenStage.remove(layer->second);
        layer=slide.layers.erase(layer);
    }
    for(const int sheet:slide.strip.pages){
        if(std::any_of(slide.layers.begin(),slide.layers.end(),[sheet](const auto& layer){return layer.first==sheet;}))continue;
        const auto picture=screenPicture(sheet);
        // In a folder only its tiles move, inside the card.
        const auto area=launcherUi.gridPages.grid;
        const int layer=!picture?-1:launcherUi.screenStage.add(width(area),height(area),screenPagePaint(sheet));
        if(layer<0)return false;
        if(!launcherUi.gridFolders.empty()&&!launcherUi.screenStage.clip(layer,area))return false;
        slide.layers.emplace_back(sheet,layer);
    }
    return true;
}

bool App::placePageSlide() {
    const auto area=launcherUi.gridPages.grid;
    // The pages of the root pass across the whole screen; those of a folder across its card.
    const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(area);
    for(const auto& [sheet,layer]:launcherUi.pageSlide.layers){
        const int slot=launcherUi.pageSlide.strip.slotOf(sheet);
        if(slot<0)continue;
        ui::MotionStage::Pose pose;
        pose.x=area.left+(slot-launcherUi.pageSlide.strip.at.position)*pitch;
        pose.y=area.top;
        if(!launcherUi.screenStage.place(layer,pose))return false;
    }
    return true;
}

// Starts the slide to a page, or turns one that is on its way. False where the pictures cannot be shown: the
// caller then shows the page at once.
bool App::slideGridPages(int sheet) {
    if(appSearch||toolClosing||launcherUi.started||launcherUi.gridMatches.empty())return false;
    endScreenSwap(true);
    if(!openScreenStage())return false;
    auto& slide=launcherUi.pageSlide;
    if(!slide.active){
        slide.strip.rest(launcherUi.gridOffset);
        slide.clock.start(std::chrono::steady_clock::now());
        slide.active=true;
    }
    slide.strip.aim(sheet);
    if(!syncPageSlide()||!placePageSlide()||!launcherUi.screenStage.commit()){endPageSlide();return false;}
    launcherUi.gridBlank=true;
    scheduleFrame();
    if(!frameArmed){endPageSlide();return false;}
    return true;
}

// The real tiles take their look back, and then the pictures above them go.
void App::endPageSlide() {
    if(!launcherUi.pageSlide.active)return;
    launcherUi.pageSlide={};
    launcherUi.gridBlank=false;
    if(launcherUi.gridViewport)RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    GdiFlush();
    if(!launcherUi.screenSwap.active)launcherUi.screenStage.close();
}

// A hand takes the pages: the ones beside the page on screen get their pictures.
void App::holdGridPages() {
    if(!gridMotionEnabled()||!openScreenStage())return; // Without motion the release alone decides.
    endScreenSwap(true);
    auto& slide=launcherUi.pageSlide;
    // Pages that the wheel or a key had sent on their way while the button was down give their pictures back
    // first: forgotten here, they would stay on the stage under the hand.
    for(const auto& [sheet,layer]:slide.layers)launcherUi.screenStage.remove(layer);
    slide.layers.clear();
    slide.strip.rest(launcherUi.gridOffset);
    slide.strip.surround(launcherUi.gridPages.pages());
    slide.active=true;
    if(!syncPageSlide()||!placePageSlide()||!launcherUi.screenStage.commit()){endPageSlide();return;}
    launcherUi.gridBlank=true;
    RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

void App::dragGridPages(int moved) {
    auto& slide=launcherUi.pageSlide;
    if(!slide.active||slide.strip.empty())return;
    const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(launcherUi.gridPages.grid);
    const double at=launcher::dragPosition(launcherUi.screenPress.origin,moved,pitch,launcherUi.gridPages.pages());
    // The strip holds pages that follow one another, so its first page gives the place of all.
    slide.strip.at.rest(at-slide.strip.pages.front());
    const int closest=slide.strip.nearest();
    if(closest==0||closest==static_cast<int>(slide.strip.pages.size())-1){
        slide.strip.surround(launcherUi.gridPages.pages());
        if(!syncPageSlide()){endPageSlide();return;}
    }
    if(!placePageSlide()||!launcherUi.screenStage.commit())endPageSlide();
}

void App::releaseGridPages(int moved,double speed) {
    const int sheets=launcherUi.gridPages.pages();
    const double pitch=launcherUi.gridFolders.empty()?width(toolFinal):width(launcherUi.gridPages.grid);
    auto& slide=launcherUi.pageSlide;
    if(!slide.active||slide.strip.empty()){
        // No pictures followed the hand: a clear pull turns one page.
        const int clear=lp(60);
        endPageSlide();
        if(std::abs(moved)>=clear)turnGridPage(launcherUi.gridOffset+(moved<0?1:-1),false);
        return;
    }
    const double at=slide.strip.pages.front()+slide.strip.at.position;
    // Towards later pages, in DIP for each millisecond: the same push counts the same on every screen.
    const double forward=-speed*96./std::max<UINT>(1,launcherScale());
    const int target=launcher::releasePage(at,forward,sheets);
    if(slide.strip.slotOf(target)<0){slide.strip.surround(sheets);if(!syncPageSlide()){endPageSlide();showGridPage(target);return;}}
    slide.strip.target=std::max(0,slide.strip.slotOf(target));
    slide.strip.at.release(slide.strip.at.position,launcher::releaseSpeed(slide.strip.at.position,slide.strip.target,
        -speed/std::max(1.,pitch),ui::motion::pageRate));
    slide.clock.start(std::chrono::steady_clock::now());
    showGridPage(target);
    RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    scheduleFrame();
    if(!frameArmed)endPageSlide();
}

// ---- One content that makes way for another: a folder that opens or closes, the launcher that arrives ----

// The items of a row of the page that is shown, as places in gridMatches: the first, and the one after the last.
std::pair<size_t,size_t> App::screenRowItems(int row) const {
    const auto end=std::min(launcherUi.gridPages.last(launcherUi.gridOffset),launcherUi.gridMatches.size());
    const auto first=launcherUi.gridPages.first(launcherUi.gridOffset)+static_cast<size_t>(row)*launcherUi.gridPages.columns;
    return {std::min(first,end),std::min(first+launcherUi.gridPages.columns,end)};
}

// The picture of such a row, not to be seen until it is placed. -1 where it cannot be made.
int App::addScreenRow(int row,const RECT& area) {
    const int sheet=launcherUi.gridOffset,up=row*launcherUi.gridPages.cellHeight;
    return launcherUi.screenStage.add(width(area),height(area),[this,sheet,row,up](HDC,DWORD* pixels,int wide,int high){
        std::fill_n(pixels,static_cast<size_t>(wide)*high,DWORD{0});
        if(paintScreenTiles(pixels,wide,high,sheet,{0,-up},false))return true;
        return paintScreenIcons(pixels,wide,high,[&](HDC dc,COLORREF){
            const auto [first,end]=screenRowItems(row);
            for(auto item=first;item<end;++item){
                auto bounds=launcherUi.gridPages.bounds(item);
                OffsetRect(&bounds,0,-up);
                drawScreenContent(dc,launcherUi.gridMatches[item],bounds,0);
            }
        });
    },{static_cast<double>(area.left),static_cast<double>(area.top+launcherUi.screenSwap.lift),1,1,0});
}

// The page that is about to arrive, a picture for each row. False where one of them cannot be made.
bool App::addScreenRows() {
    auto& rows=launcherUi.screenSwap.rows;
    for(int row=0;;++row){
        const auto [first,end]=screenRowItems(row);
        if(first==end)return !rows.empty();
        RECT area=launcherUi.gridPages.grid;
        area.top+=row*launcherUi.gridPages.cellHeight;area.bottom=area.top+launcherUi.gridPages.cellHeight;
        const int layer=addScreenRow(row,area);
        if(layer<0)return false;
        rows.push_back({layer,area});
    }
}

// The picture behind the launcher arrived while the rows are on their way. The tile of a folder takes its colour
// from it, so the rows that have one are painted again; the next frame puts them where they were.
void App::recolorScreenRows() {
    auto& rows=launcherUi.screenSwap.rows;
    if(!launcherUi.screenSwap.active||launcherUi.screenSwap.whole)return;
    for(size_t row=0;row<rows.size();++row){
        const auto [first,end]=screenRowItems(static_cast<int>(row));
        const auto folder=[](const AppItem& item){return item.kind==AppKind::folder;};
        if(std::none_of(launcherUi.gridMatches.begin()+static_cast<ptrdiff_t>(first),launcherUi.gridMatches.begin()+static_cast<ptrdiff_t>(end),folder))continue;
        const int layer=addScreenRow(static_cast<int>(row),rows[row].area);
        if(layer<0)continue; // It keeps the colour of the theme until it has arrived.
        launcherUi.screenStage.remove(rows[row].layer);
        rows[row].layer=layer;
    }
}

// Before the change: keeps a picture of what is there, and hides the real content until the movement ends.
bool App::leaveScreenContent(bool keep) {
    if(!launcherScreen())return false;
    endPageSlide();
    endScreenSwap(false);
    if(!openScreenStage())return false;
    launcherUi.screenSwap={};
    if(!keep){launcherUi.screenSwap.prepared=true;return true;}
    if(const auto picture=screenPicture(launcherUi.gridOffset)){
        launcherUi.screenSwap.outArea=picture->area;
        launcherUi.screenSwap.out=launcherUi.screenStage.add(width(picture->area),height(picture->area),picture->paint,
            {static_cast<double>(picture->area.left),static_cast<double>(picture->area.top)});
        if(launcherUi.screenSwap.out<0){launcherUi.screenStage.close();return false;}
    }
    launcherUi.screenSwap.prepared=true;
    return true;
}

// After the change: the picture of the new content arrives while the old one leaves. A scale other than 1 is
// where the old one ends and where the new one starts; focus is the point that stays in place.
void App::enterScreenContent(double outScale,double inScale,std::optional<POINT> focus,int duration,bool arrive) {
    if(!launcherUi.screenSwap.prepared)return;
    auto& swap=launcherUi.screenSwap;
    // What comes up from below does so row by row.
    if(arrive&&swap.lift&&!appSearch&&launcherUi.gridFolders.empty()&&!launcherUi.gridMatches.empty()){
        if(!addScreenRows()){endScreenSwap(true);return;}
    }else if(const auto picture=arrive?screenPicture(launcherUi.gridOffset):std::nullopt){
        swap.inArea=picture->area;
        ui::MotionStage::Pose start{static_cast<double>(picture->area.left),static_cast<double>(picture->area.top)};
        start.opacity=0;
        swap.in=launcherUi.screenStage.add(width(picture->area),height(picture->area),picture->paint,start);
    }
    if(swap.in<0&&swap.out<0&&swap.rows.empty()){endScreenSwap(true);return;}
    swap.outScale=outScale;swap.inScale=inScale;
    RECT whole{};GetClientRect(tool,&whole);
    swap.focus=focus.value_or(POINT{width(whole)/2,height(whole)/2});
    swap.duration=std::max(1,duration);
    swap.clock.start(std::chrono::steady_clock::now());
    swap.prepared=false;
    swap.active=true;
    launcherUi.screenVeil=true;
    if(!placeScreenSwap(0)||!launcherUi.screenStage.commit()){endScreenSwap(true);return;}
    // Underneath, the new content is in place and shows nothing yet. During root arrival only the tiles in
    // gridViewport are hidden by screenVeil; the search field, backdrop and dots on tool stay unchanged.
    const bool onlyViewport=launcherUi.gridFolders.empty()&&!appSearch&&swap.lift&&!swap.whole&&launcherUi.gridViewport!=nullptr;
    bool blanked=false;
    if(onlyViewport&&IsWindowVisible(launcherUi.gridViewport)){
        RECT area{};
        if(GetClientRect(launcherUi.gridViewport,&area)&&!IsRectEmpty(&area)){
            if(const auto dc=GetDCEx(launcherUi.gridViewport,nullptr,DCX_CACHE|DCX_CLIPSIBLINGS)){
                paintLauncherUnder(dc,launcherUi.gridViewport,area);
                blanked=RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_VALIDATE|RDW_NOERASE|RDW_ALLCHILDREN)!=FALSE;
                ReleaseDC(launcherUi.gridViewport,dc);
            }
        }
    }
    if(!blanked)
        RedrawWindow(onlyViewport?launcherUi.gridViewport:tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    scheduleFrame();
    if(!frameArmed)endScreenSwap(true);
}

bool App::placeScreenSwap(double progress) {
    auto& swap=launcherUi.screenSwap;
    const double moved=ui::motion::settle(progress),shown=ui::ease(std::min(1.,progress*1.7));
    const auto pose=[&](const RECT& area,double scale,double opacity){
        ui::MotionStage::Pose pose{static_cast<double>(area.left),static_cast<double>(area.top),scale,scale,opacity};
        pose.anchorX=std::clamp(static_cast<double>(swap.focus.x-area.left)/std::max(1,static_cast<int>(width(area))),0.,1.);
        pose.anchorY=std::clamp(static_cast<double>(swap.focus.y-area.top)/std::max(1,static_cast<int>(height(area))),0.,1.);
        return pose;
    };
    if(swap.out>=0&&!launcherUi.screenStage.place(swap.out,pose(swap.outArea,std::lerp(1.,swap.outScale,moved),1-shown)))return false;
    if(swap.in>=0&&!launcherUi.screenStage.place(swap.in,pose(swap.inArea,std::lerp(swap.inScale,1.,moved),shown)))return false;
    const int count=static_cast<int>(swap.rows.size());
    for(int row=0;row<count;++row){
        auto& it=swap.rows[static_cast<size_t>(row)];
        if(swap.leaving){
            // Down as it came up: slowly at first, and it is gone before it has gone far.
            it.lift=it.liftFrom+swap.lift*progress*progress;
            it.shown=it.shownFrom*(1-shown);
        }else if(swap.turned){
            it.lift=it.liftFrom*(1-moved);
            it.shown=std::lerp(it.shownFrom,1.,shown);
        }else{
            const double own=ui::motion::rowProgress(progress,row,count,static_cast<double>(ui::motion::showRow)/swap.duration);
            it.lift=swap.lift*(1-ui::ease(own));
            it.shown=ui::ease(std::min(1.,own*1.8));
        }
        if(!launcherUi.screenStage.place(it.layer,{static_cast<double>(it.area.left),it.area.top+it.lift,1,1,it.shown}))return false;
    }
    return true;
}

void App::endScreenSwap(bool repaint) {
    const bool was=launcherUi.screenSwap.active||launcherUi.screenSwap.prepared||launcherUi.screenVeil;
    const bool onlyViewport=launcherUi.gridFolders.empty()&&!appSearch&&launcherUi.screenSwap.lift&&!launcherUi.screenSwap.whole&&launcherUi.gridViewport!=nullptr;
    launcherUi.screenSwap={};
    launcherUi.screenVeil=false;
    if(!was)return;
    if(repaint&&tool){
        if(onlyViewport&&!launcherUi.visibleGrid.empty()&&IsWindowVisible(launcherUi.gridViewport)){
            InvalidateRect(launcherUi.gridViewport,nullptr,FALSE);
            paintGridPage();
            if(GetUpdateRect(launcherUi.gridViewport,nullptr,FALSE))
                RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        }else{
            RedrawWindow(onlyViewport?launcherUi.gridViewport:tool,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        }
        GdiFlush();
        if(!toolClosing)traceSettled(tool,launcherUi.visibleGrid.size());
    }
    if(!launcherUi.pageSlide.active)launcherUi.screenStage.close();
}

bool App::screenMoving() const {
    return (launcherUi.pageSlide.active&&!launcherUi.screenPress.dragging)||launcherUi.screenSwap.active||launcherUi.backdropFadeStarted.has_value();
}

void App::animateScreenMotion() {
    const auto now=std::chrono::steady_clock::now();
    const double speed=motionSpeed*cfg.launcherSpeed/100.;
    if(launcherUi.backdropFadeStarted){
        const std::chrono::duration<double,std::milli> age=now-*launcherUi.backdropFadeStarted;
        const double progress=age.count()*speed/ui::motion::open;
        if(progress>=1||!launcherUi.backdropFade.show(1-ui::ease(progress))){launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();}
    }
    if(launcherUi.screenSwap.active){
        const double progress=launcherUi.screenSwap.clock.age(now)*speed/launcherUi.screenSwap.duration;
        // The launcher that closes is destroyed by its own fade, which ends at the same time.
        if(progress>=1)endScreenSwap(!toolClosing);
        else if(!placeScreenSwap(progress)||!launcherUi.screenStage.commit())endScreenSwap(true);
    }
    if(launcherUi.pageSlide.active&&!launcherUi.screenPress.dragging){
        auto& slide=launcherUi.pageSlide;
        slide.strip.at.advance(slide.strip.target,slide.clock.step(now)*speed,ui::motion::pageRate,slideWithin);
        if(!slide.strip.moving()||!placePageSlide()||!launcherUi.screenStage.commit())endPageSlide();
    }
}

// Everything takes its final look at once: no further frame can be asked for, or what moved is about to change.
void App::stopScreenMotion(bool repaint) {
    if(launcherUi.screenPress.dragging)takeScreenPress(); // The pages that the hand held are put away here.
    launcherUi.backdropFade.reset();launcherUi.backdropFadeStarted.reset();
    if(launcherUi.pageSlide.active){
        launcherUi.pageSlide={};
        launcherUi.gridBlank=false;
        if(repaint&&launcherUi.gridViewport)RedrawWindow(launcherUi.gridViewport,nullptr,nullptr,RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    }
    endScreenSwap(repaint);
    launcherUi.gridBlank=false;
    launcherUi.screenStage.close();
}

// The launcher arrives: the rows of its page come up from below, one after the other, while the window fades in
// around them. When it leaves, the page sinks and nothing takes its place.
void App::startScreenShow() {
    const bool tracing=dataProfile()==DataProfile::development&&!toolClosing&&tool!=nullptr;
    const auto stageStart=tracing?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
    auto& swap=launcherUi.screenSwap;
    const int lift=lp(toolClosing?ui::motion::showSink:ui::motion::showRise);
    const int duration=toolClosing?ui::motion::stageOut:ui::motion::show;
    if(swap.active&&!swap.rows.empty()){
        // Closed while it arrives, or asked for again while it leaves: it turns round where it is.
        for(auto& row:swap.rows){row.liftFrom=row.lift;row.shownFrom=row.shown;}
        swap.leaving=toolClosing;swap.turned=true;
        swap.lift=lift;swap.duration=duration;
        swap.clock.start(std::chrono::steady_clock::now());
        return;
    }
    stopScreenMotion(false);
    if(!leaveScreenContent(toolClosing)){
        if(tracing)traceStage(tool,0,launcherUi.visibleGrid.size(),launcherUi.screenVeil,
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-stageStart).count());
        return;
    }
    swap.lift=lift;swap.leaving=toolClosing;
    if(swap.out>=0){
        swap.rows.push_back({std::exchange(swap.out,-1),swap.outArea,0,1,0,1});
        swap.whole=true;
    }
    enterScreenContent(1,1,std::nullopt,duration,!toolClosing);
    if(tracing)traceStage(tool,swap.rows.size(),launcherUi.visibleGrid.size(),launcherUi.screenVeil,
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-stageStart).count());
}
}
