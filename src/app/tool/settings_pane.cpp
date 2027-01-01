#include "app/app.h"
#include "app/redraw_hold.h"
#include "app/tool/plugin_list_cache.h"
#include "app/tool/settings_choices.h"
#include "app/tool/settings_paint.h"
#include "app/tool/settings_page_builder.h"

namespace dx {
namespace {
namespace frame=ui::settingsFrame;
constexpr int settingsFieldPadding = 10;
constexpr int settingsSearchPadding = 34;
constexpr wchar_t settingsSearchCue[] = L"設定を検索";
// The list of pages starts and ends this far inside the panel, clear of its corners.
constexpr int settingsNavInset=3;

bool isClass(HWND control,const wchar_t* name) {
    wchar_t cls[32]{};
    return GetClassNameW(control,cls,32)&&!lstrcmpiW(cls,name);
}

LRESULT CALLBACK moduleOrderList(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND){eraseBelowRows(hwnd,reinterpret_cast<HDC>(w));return 1;}
    if(msg==WM_MOUSEWHEEL){
        // With every row in sight the wheel is for the page behind the list.
        RECT client{};GetClientRect(hwnd,&client);
        if(SendMessageW(hwnd,LB_GETCOUNT,0,0)*SendMessageW(hwnd,LB_GETITEMHEIGHT,0,0)<=client.bottom)
            return SendMessageW(GetParent(hwnd),msg,w,l);
        // Use one row per detent. Keep partial deltas without basing travel on input timing.
        const int delta=static_cast<int>(static_cast<INT_PTR>(context))+GET_WHEEL_DELTA_WPARAM(w);
        if(SetWindowSubclass(hwnd,moduleOrderList,key,static_cast<DWORD_PTR>(static_cast<INT_PTR>(delta%WHEEL_DELTA)))){
            const int steps=delta/WHEEL_DELTA;
            SCROLLINFO scroll{sizeof(scroll),SIF_RANGE|SIF_PAGE|SIF_POS};
            if(steps&&GetScrollInfo(hwnd,SB_VERT,&scroll)){
                const int last=std::max(scroll.nMin,scroll.nMax-std::max(0,static_cast<int>(scroll.nPage)-1));
                SendMessageW(hwnd,LB_SETTOPINDEX,std::clamp(scroll.nPos-steps,scroll.nMin,last),0);
            }
            return 0;
        }
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,moduleOrderList,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

static_assert(frame::fieldHeight==ui::controlHeight&&frame::navRow>=ui::hitTarget,
    "the settings window uses the shared sizes");
}

// The search box, the list of pages and the page. Both panes are shown once everything in them has its place: until
// then a control would draw itself in the corner where it is made.
void App::buildSettings() {
    const auto makePane=[&](const wchar_t* title) {
        return CreateWindowExW(WS_EX_CONTROLPARENT,settingsPaneClass,title,
            WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
    };
    // The search field is above the list of pages, so it also comes first for the keyboard.
    find=child(tool,L"EDIT",L"",setting+90,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    toolChildren.push_back(find);
    const auto cue=uiText(settingsSearchCue);
    SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(cue.c_str())); // Also with the focus, like the launcher.
    // Zero margins keep typed text aligned with the custom-drawn cue.
    SendMessageW(find,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(0,0));
    if(find)SetWindowSubclass(find,settingsCueSkin,0,reinterpret_cast<DWORD_PTR>(this));
    nameControl(find,cue);
    if(find&&setupStep>=0)ShowWindow(find,SW_HIDE); // The setup has no list of pages and nothing to search.
    settingsNav.window=makePane(uiText(L"カテゴリー").c_str());
    settingsBody.window=makePane(uiText(L"設定ページ").c_str());
    if(!settingsBody.window||!settingsNav.window)return;
    settingsLinks.clear();
    for(const auto& place:ui::settingsNavPlaces(settingsPageCount(),0,1,0))
        settingsLinks.push_back(button(settingsNav.window,uiText(pages[static_cast<size_t>(place.page)]).c_str(),nav+place.page,0,0,1));
    if(setupStep>=0)buildSetupButtons();
    fillSettingsPage();
    for(const auto pane:{settingsNav.window,settingsBody.window})if(pane!=settingsNav.window||setupStep<0)
        SetWindowPos(pane,nullptr,0,0,0,0,
            SWP_SHOWWINDOW|SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);
}

// Makes the controls of the page, in place of those that are there. Nothing may be drawn meanwhile: the caller hides
// or holds the pane and paints it afterwards. kept: the search box of the plugin page, which stays as it is.
void App::fillSettingsPage(HWND kept) {
    startupShown.reset();
    if(settingsShown()!=settingsBuiltPage)settingsBody.scroll=0;
    // Leaving the page drops an open plugin editor: the page is not refreshed while one is open.
    if(page!=pluginsPage){
        pluginPage.editId.clear();
        pluginPage.detailId.clear();
        pluginPage.filter.clear();
        pluginPage.filterDraft.reset();
        leavePluginSettings();
    }
    if(pluginPage.editId.empty())pluginPage.editWidget.clear();
    // The plugins folder is read again when the page is opened or its files may have changed; what was read is
    // dropped when another page is shown.
    if(page!=pluginsPage||page!=settingsBuiltPage||pluginPage.stale)forgetPluginList();
    pluginPage.stale=false;
    settingsBuiltPage=settingsShown();
    // Nothing may point to the controls once they go.
    settingsRows.clear();galleryButtons.clear();
    toolList=gameEdit=ruleEdit=cityEdit=pluginFilterEdit=nullptr;
    pluginPage.editDefinition.reset();
    pluginPage.sampleWindow=nullptr;pluginPage.sample.reset();
    settingsBody.motion={};
    for(HWND child=GetWindow(settingsBody.window,GW_CHILD);child;){
        const HWND next=GetWindow(child,GW_HWNDNEXT);
        if(child!=kept)DestroyWindow(child);
        child=next;
    }

    SettingsPageBuilder builder{*this,settingsBody,settingsRows,pluginFilterEdit,kept};
    if(setupStep>=0)builder.setup();
    else switch(page){
    case 0:builder.general();break;
    case 1:builder.appearance();break;
    case 2:builder.bar();break;
    case 3:builder.dock();break;
    case 4:builder.wallpaper();break;
    case 5:builder.widgets();break;
    case 6:builder.media();break;
    case 7:builder.notifications();break;
    case 8:builder.weather();break;
    case 9:builder.monitor();break;
    case 10:builder.shortcuts();break;
    case 11:builder.performance();break;
    case 12:builder.recovery();break;
    case 13:builder.about();break;
    case pluginsPage:
        builder.plugins();
        // The filter can hide its plugin, or its widget is gone: no editor was made, and none may be taken as open.
        if(!pluginPage.editDefinition){pluginPage.editId.clear();pluginPage.editWidget.clear();}
        break;
    case launcherPage:builder.launcherSettings();break;
    case debugPage:builder.debug();break;
    }
    if(kept&&pluginFilterEdit!=kept)DestroyWindow(kept); // The list is gone, and its box with it.
    if(toolList&&!SetWindowSubclass(toolList,moduleOrderList,0,0))log(L"Could not set the module list handler");
    if(page==8)updateWeatherSettings();
    else layoutSettings();
}

// The page made again, or another one in its place. Its pane, the search box and the list of pages stay on screen, with
// what is typed, the focus and how far the list is scrolled.
void App::replaceSettingsPage(HWND kept) {
    closeSettingChoices(true);
    const HWND focused=GetFocus();
    const int focusId=IsChild(settingsBody.window,focused)?GetDlgCtrlID(focused):0;
    const bool turned=settingsShown()!=settingsBuiltPage;
    settingsBuilding=IsWindowVisible(tool)!=FALSE;
    if(turned){
        KillTimer(bar,searchTimer); // The words in the search box asked for another page than this.
        if(GetCapture()==settingsBody.window)ReleaseCapture(); // The scroll bar of the page that goes.
        if(settingsMotion())beginToolFade(ui::motion::change,settingsPageArea());
    }
    RedrawHold hold(settingsBody.window); // The pane stays on screen, unlike in buildSettings(), where it is new.
    fillSettingsPage(kept);
    settingsBuilding=false;
    hold.release();
    if(turned){
        auto header=settingsPageArea();
        if(setupStep<0)header.bottom=p(frame::header); // The setup says below the page how far it is.
        RedrawWindow(tool,&header,nullptr,RDW_INVALIDATE|RDW_NOERASE);
        if(const auto link=setupStep<0?GetDlgItem(settingsNav.window,nav+page):nullptr)
            NotifyWinEvent(EVENT_OBJECT_SELECTION,link,OBJID_CLIENT,CHILDID_SELF); // It was not made again.
    }
    paintSettings(settingsBody.window,false);
    RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    startSettingsPlate();
    if(!focusId||(focused==kept&&pluginFilterEdit==kept))return;
    if(const auto control=GetDlgItem(settingsBody.window,focusId);control&&IsWindowEnabled(control)){
        SetFocus(control);
        ensureSettingVisible(control);
    }else SetFocus(tool); // The caller may choose a neighbour.
}

RECT App::settingsPageArea() const {
    RECT area{};
    GetClientRect(tool,&area);
    if(setupStep<0)area.left=settingsSidebar()+1;
    return area;
}

// The store has a pane and a box of its own; the rows are the same.
void App::buildStorePage() {
    storeShownPlugins=cfg.plugins;
    const HWND box=std::exchange(storeSearchEdit,nullptr);
    SettingsPageBuilder builder{*this,storeBody,storeRows,storeSearchEdit,box};
    builder.store();
    if(box&&storeSearchEdit!=box)DestroyWindow(box); // The list or the view is gone, and its box with it.
}

namespace {
void clampSettingsScroll(int& scroll,ui::SettingsScrollMotion& motion,int extent,int viewport) {
    const int limit=std::max(0,extent-viewport);
    scroll=std::clamp(scroll,0,limit);
    if(motion.target>limit)motion={};
}
}

// The native EDIT stays one line tall; its padded frame is drawn in the parent.
void App::placeSettingsEdit(ControlMoves& moves,HWND control,const RECT& face,int leftPadding) const {
    if(!control)return;
    int lineHeight=p(20);
    if(const auto dc=GetDC(control)){
        const auto previous=SelectObject(dc,editFont);
        TEXTMETRICW text{};
        if(GetTextMetricsW(dc,&text)&&text.tmHeight)lineHeight=text.tmHeight;
        SelectObject(dc,previous);
        ReleaseDC(control,dc);
    }
    moves.add(control,face.left+leftPadding,face.top+(height(face)-lineHeight)/2,
        width(face)-leftPadding-p(settingsFieldPadding),lineHeight);
}

const SettingsPane* App::pagePane(HWND window) const {
    if(!window)return nullptr;
    return window==settingsBody.window?&settingsBody:window==storeBody.window?&storeBody:nullptr;
}

// Paints the window or one of its panes with everything in it. Each control covers its own area, so nothing is erased
// first, which could be seen. Only a list leaves what lies below its rows to WM_ERASEBKGND.
// RDW_FRAME: the controls were moved without redrawing, the scroll bar of a list included.
void App::paintSettings(HWND window,bool now) {
    if(!window)return;
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_NOERASE|RDW_ALLCHILDREN);
    for(const auto rows:{toolList,settingsChoicePopup.list})
        if(rows&&IsChild(window,rows))InvalidateRect(rows,nullptr,TRUE);
    // Now: queued mouse input would otherwise delay WM_PAINT, as while the thumb is dragged.
    if(now)RedrawWindow(window,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
}

// resized: the window has a new size, so all of it is painted.
void App::layoutSettings(bool resized) {
    if(!tool||!settingsBody.window||!settingsNav.window||settingsLayout)return;
    settingsLayout=true;
    RECT toolArea{};GetClientRect(tool,&toolArea);
    // Leave the window's native resize grips outside both clipped viewports.
    const int sidebar=settingsSidebar(), header=p(frame::header), grip=p(7), foot=p(setupStep<0?10:60);
    const int navLeft=p(frame::panelInset+settingsNavInset), navRight=p(frame::panelInset+frame::panelWidth-settingsNavInset);
    // Nothing is drawn until everything has its place.
    ControlMoves frameMoves(tool),navMoves(settingsNav.window);
    frameMoves.add(GetDlgItem(tool,setting+98),toolArea.right-p(40),p(12),p(frame::close),p(frame::close));
    placeSettingsEdit(frameMoves,find,{p(frame::navEdge),p(frame::searchTop),p(frame::navEdge)+settingsNavWidth(),
        p(frame::searchTop+frame::searchHeight)},p(settingsSearchPadding));
    frameMoves.add(settingsNav.window,navLeft,p(frame::navTop),navRight-navLeft,toolArea.bottom-p(frame::navTop)-p(frame::panelInset)-foot);
    frameMoves.add(settingsBody.window,sidebar+1,header,toolArea.right-sidebar-grip-1,toolArea.bottom-header-foot);
    if(setupStep>=0&&setupNextButton&&setupBackButton){
        const auto column=ui::settingsColumn(0,toolArea.right,p(frame::margin),p(frame::contentWidest));
        const int buttonWidth=p(112),tall=p(32),top=toolArea.bottom-p(46),right=column.left+column.width;
        frameMoves.add(setupNextButton,right-buttonWidth,top,buttonWidth,tall);
        frameMoves.add(setupBackButton,right-2*buttonWidth-p(ui::space::s),top,buttonWidth,tall);
    }
    const bool frameMoved=frameMoves.apply(); // First: the rest is measured in the panes.
    RECT navArea{},mainArea{};
    GetClientRect(settingsNav.window,&navArea);GetClientRect(settingsBody.window,&mainArea);
    auto& navigation=settingsNav;
    const auto places=ui::settingsNavPlaces(settingsPageCount(),p(2),p(frame::navRow),p(frame::navGroupGap));
    navigation.extent=places.empty()?0:places.back().top+p(frame::navRow)+p(4);
    int selectedTop=-1;
    for(const auto& place:places)if(place.page==page)selectedTop=place.top;
    // A page that is newly chosen, as by a command or a search, is brought into view. Later the list stays
    // where the user has scrolled it.
    if(selectedTop>=0&&settingsPlate.page!=page){
        navigation.scroll=std::min(navigation.scroll,selectedTop-p(2));
        navigation.scroll=std::max(navigation.scroll,selectedTop+p(frame::navRow)+p(4)-height(navArea));
    }
    clampSettingsScroll(navigation.scroll,navigation.motion,navigation.extent,height(navArea));
    // The rows give the scroll bar its room only when there is one.
    const int navWidth=settingsNavWidth()-(navigation.extent>height(navArea)?p(6):0);
    for(size_t i=0;i<places.size()&&i<settingsLinks.size();++i)
        navMoves.add(settingsLinks[i],p(frame::navEdge)-navLeft,places[i].top-navigation.scroll,navWidth,p(frame::navRow));
    const bool navMoved=navMoves.apply();
    moveSettingsPlate(selectedTop);

    const auto column=ui::settingsColumn(sidebar,toolArea.right,p(frame::margin),p(frame::contentWidest));
    layoutPaneRows(settingsBody,settingsRows,column.left-sidebar-1,column.width,mainArea);
    settingsLayout=false;
    layoutSettingChoices();
    updateSettingsHeaderRule();
    if(settingsBuilding){
        // The page is painted once it is complete. The list of pages can be on screen already.
        if(navMoved)paintSettings(settingsNav.window,false);
        return;
    }
    if(resized||frameMoved){paintSettings(tool);return;}
    if(navMoved)paintSettings(settingsNav.window);
    paintSettings(settingsBody.window);
    paintSettings(settingsChoicePopup.window); // A sibling of the page, over its rows.
}

// The rows of a page, measured, put one under another and placed in their pane.
void App::layoutPaneRows(SettingsPane& pane,std::vector<SettingsRow>& rows,int left,int content,const RECT& mainArea) {
    const auto grid=ui::settingsGrid([this](int value){return p(value);});
    const auto fontOf=[this](HWND control) {
        switch(textStyle(control)){
        case SettingsText::note:
        case SettingsText::badge:return smallFont;
        case SettingsText::heading:return headline;
        case SettingsText::title:return bold;
        default:return font;
        }
    };
    const auto wantsOf=[&](const SettingsRow& row) {
        std::vector<int> wants;
        wants.reserve(row.controls.size());
        for(const auto control:row.controls){
            if(isClass(control,L"STATIC"))wants.push_back(static_cast<int>(ui::textSize(windowText(control),fontOf(control),0).cx)+
                p(textStyle(control)==SettingsText::badge?16:2));
            else if(isClass(control,L"BUTTON")){
                wants.push_back(GetPropW(control,settingChoice)?p(settingFieldWidth):
                    std::max(p(GetPropW(control,settingPill)?44:64),static_cast<int>(ui::textSize(windowText(control),font,0).cx)+p(24)));
            }else wants.push_back(p(settingFieldWidth)); // A box of a plugin's own settings.
        }
        return wants;
    };
    std::vector<ui::SettingsRowPlan> plans;
    std::vector<ui::SettingsStackRow> stacked;
    plans.reserve(rows.size());stacked.reserve(rows.size());
    for(const auto& row:rows){
        int tall=p(row.height);
        // The module list shows every module where the page has the room, also one that is added back without
        // rebuilding, so that it needs no scroll bar. On a low screen it shows fewer whole rows, to stay in sight
        // together with its buttons.
        if(toolList&&!row.controls.empty()&&row.controls.front()==toolList){
            const int item=p(listItemHeight(setting+92));
            const int lines=std::clamp((height(mainArea)-2*grid.padY-p(64))/item,4,static_cast<int>(modules.size())-1);
            tall=lines*item+2*grid.padY;
        }
        plans.push_back(ui::planSettingsRow({row.columns,tall,wantsOf(row)},content,grid,
            [&](size_t at,int room) {
                const auto control=row.controls[at];
                if(control&&control==pluginPage.sampleWindow)return pluginSampleHeight(room);
                if(!isClass(control,L"STATIC"))return grid.control;
                const auto text=windowText(control);
                // An empty text still takes its line, so that what arrives later has a place.
                return static_cast<int>(ui::textSize(text.empty()?L" ":text,fontOf(control),std::max(1,room)).cy);
            }));
        stacked.push_back({row.columns,row.grouped,plans.back().height});
    }
    const auto stack=ui::stackSettingsRows(stacked,grid);
    pane.extent=stack.extent;
    clampSettingsScroll(pane.scroll,pane.motion,pane.extent,height(mainArea));
    pane.sections.clear();pane.rules.clear();pane.hero={};
    for(const auto& span:stack.cards)
        pane.sections.push_back({left,span.from-pane.scroll,left+content,span.to-pane.scroll});
    for(const int rule:stack.rules)
        pane.rules.push_back({left+grid.padX,rule-pane.scroll,left+content-grid.padX,rule-pane.scroll+1});
    ControlMoves pageMoves(pane.window);
    for(size_t r=0;r<rows.size();++r){
        const auto& row=rows[r];
        const int y=stack.tops[r]-pane.scroll;
        if(row.columns==SettingsColumns::hero){
            pane.hero={left,y,left+content,y+plans[r].height};
            pane.heroTile=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(row.controls[1],settingTile)))-1;
        }
        for(size_t i=0;i<row.controls.size();++i){
            const auto control=row.controls[i];
            const auto& cell=plans[r].cells[i];
            const RECT box{left+cell.x,y+cell.y,left+cell.x+cell.width,y+cell.y+cell.height};
            if(isClass(control,L"EDIT"))placeSettingsEdit(pageMoves,control,box,
                p(settingsSearchBox(control)?settingsSearchPadding:settingsFieldPadding));
            else pageMoves.add(control,box.left,box.top,width(box),height(box));
        }
    }
    pageMoves.apply();
}

// The width of a row of the sidebar, which has the same room on both sides within its panel.
int App::settingsNavWidth() const { return p(frame::panelWidth)-2*p(frame::navEdge-frame::panelInset); }

COLORREF App::settingsGround() const { return highContrast()?palette().base:palette().sidebar; }
COLORREF App::settingsPanel() const {
    const auto c=palette();
    return highContrast()?c.sidebar:ui::mix(c.base,c.card,.35);
}
COLORREF App::settingsInset(COLORREF under,double strength) const {
    const auto c=palette();
    return highContrast()?c.base:ui::mix(under,c.text,(lightTheme()?.055:.08)*strength);
}

// The line under the header is there only while something of the page is above it.
void App::updateSettingsHeaderRule() {
    const bool wanted=settingsBody.scroll>0;
    if(wanted==settingsHeaderRule)return;
    settingsHeaderRule=wanted;
    const RECT line{settingsSidebar()+1,p(frame::header)-1,32767,p(frame::header)};
    InvalidateRect(tool,&line,FALSE);
}

// Where the plate behind the selected page is now, from the top of the list.
double App::settingsPlateTop() const {
    if(settingsPlate.waiting)return settingsPlate.from;
    if(!settingsPlate.start)return settingsPlate.to;
    const double progress=std::min(1.0,motionSince(settingsPlate.start)/static_cast<double>(ui::motion::change));
    return settingsPlate.from+(settingsPlate.to-settingsPlate.from)*ui::ease(progress);
}

void App::moveSettingsPlate(int top) {
    auto& plate=settingsPlate;
    if(plate.page==page&&plate.to==top)return;
    const bool turned=plate.page>=0&&plate.page!=page,slides=turned&&animationsEnabled();
    // A slide under way turns from where it is; a new size of the list moves the plate at once.
    const auto before=plate;
    plate={page,turned?before.drawn:top,top,0};
    plate.drawn=slides?plate.from:top;
    // The row that was chosen loses its colours, also where the plate has not reached it.
    redrawSettingsPlate(std::min<double>({static_cast<double>(before.to),before.drawn,plate.from,static_cast<double>(top)}),
        std::max<double>({static_cast<double>(before.to),before.drawn,plate.from,static_cast<double>(top)}));
    if(!slides)return;
    // Building the page takes much of the time of the slide, so the way begins when the page can be seen.
    plate.waiting=true;
    if(!settingsBuilding)startSettingsPlate();
}

void App::startSettingsPlate() {
    auto& plate=settingsPlate;
    if(!plate.waiting)return;
    plate.waiting=false;
    if(SetTimer(bar,settingsPlateTimer,std::max(8u,1000u/std::max(60u,displayHz)),nullptr))
        plate.start=ticks();
    else redrawSettingsPlate(std::exchange(plate.drawn,plate.to),plate.to);
}

void App::redrawSettingsPlate(double from,double to) {
    if(!settingsNav.window)return;
    RECT client{};
    GetClientRect(settingsNav.window,&client);
    const auto strip=plateStrip(from,to,p(frame::navRow),settingsNav.scroll,p(2),client);
    if(!IsRectEmpty(&strip))
        RedrawWindow(settingsNav.window,&strip,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
}

void App::animateSettingsPlate() {
    if(!settingsPlate.start||!settingsNav.window){KillTimer(bar,settingsPlateTimer);settingsPlate.start=0;return;}
    if(motionSince(settingsPlate.start)>=ui::motion::change){KillTimer(bar,settingsPlateTimer);settingsPlate.start=0;}
    // The rows and the pane draw it where it is now, however late each of them is painted.
    const double from=std::exchange(settingsPlate.drawn,settingsPlateTop());
    redrawSettingsPlate(from,settingsPlate.drawn);
}

// The part of the plate in a row of the list, or between two rows. row is in the coordinates of dc.
void App::drawSettingsPlate(HDC dc,RECT row) const {
    if(settingsPlate.page<0||settingsPlate.to<0)return;
    const auto c=palette();
    ui::card(dc,row,p(ui::rowRadius),highContrast()?GetSysColor(COLOR_HIGHLIGHT):ui::mix(settingsPanel(),c.accent,lightTheme()?.14:.2));
}

bool App::settingsSearchBox(HWND edit) const {
    if(edit==find)return true;
    const int id=GetDlgCtrlID(edit)-setting;
    return (page==pluginsPage&&edit==pluginFilterEdit&&id==pluginFilterField)||
        (edit==storeSearchEdit&&id==galleryQueryField);
}

RECT App::settingsEditFrame(HWND edit) const {
    RECT frame{};
    GetWindowRect(edit,&frame);
    MapWindowPoints(HWND_DESKTOP,GetParent(edit),reinterpret_cast<POINT*>(&frame),2);
    const bool search=settingsSearchBox(edit);
    const int high=p(search?frame::searchHeight:frame::fieldHeight);
    frame.left-=p(search?settingsSearchPadding:settingsFieldPadding);
    frame.right+=p(settingsFieldPadding);
    frame.top-=(high-height(frame))/2;
    frame.bottom=frame.top+high;
    return frame;
}

void App::drawSettingsEdit(HDC dc,HWND edit,const ui::Theme& c) const {
    if(!edit||(edit==find&&setupStep>=0))return;
    const auto frame=settingsEditFrame(edit);
    const bool sidebar=edit==find,search=settingsSearchBox(edit),focused=GetFocus()==edit;
    const auto face=settingsInset(sidebar?settingsPanel():c.card);
    // A field is set into its surface and has no frame. The search has the focus whenever the window opens, so
    // that its edge says so quietly; a field of a page shows the colour of the focus.
    const auto edge=highContrast()?focused?c.focus:c.line:!focused?CLR_INVALID:sidebar?ui::mix(face,c.text,.13):c.focus;
    ui::card(dc,frame,search?height(frame)/2:p(ui::controlRadius),face,edge);
    if(search)ui::icon(dc,Glyph::search,symbolAt(frame.left+p(12),frame.top+(height(frame)-p(15))/2,p(15)),
        ui::readable(c.quiet,c.text,face));
}

bool App::focusSettingsEditAt(HWND parent,POINT point) const {
    const auto hit=[&](HWND edit) {
        const auto frame=settingsEditFrame(edit);
        if(!PtInRect(&frame,point))return false;
        SetFocus(edit);
        return true;
    };
    if(find&&GetParent(find)==parent)return setupStep<0&&hit(find);
    for(auto child=GetWindow(parent,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
        if(isClass(child,L"EDIT")&&hit(child))return true;
    return false;
}

RECT App::settingsScrollTrack(const SettingsPane& pane) const {
    RECT area{};GetClientRect(pane.window,&area);
    if(pane.extent<=height(area)||height(area)<p(55))return {};
    return {area.right-p(settingsScrollRail),p(7),area.right,area.bottom-p(7)};
}

RECT App::settingsThumb(const SettingsPane& pane,RECT track) const {
    const int viewport=height(track)+2*p(7);
    const int h=std::max(p(24),MulDiv(height(track),viewport,pane.extent));
    const int y=track.top+MulDiv(pane.scroll,height(track)-h,pane.extent-viewport);
    return {track.left,y,track.right,y+h};
}

void App::scrollSettings(SettingsPane& pane,int scroll) {
    if(settingsLayout||!pane.window)return;
    RECT area{};GetClientRect(pane.window,&area);
    scroll=std::clamp(scroll,0,std::max(0,pane.extent-height(area)));
    if(scroll==pane.scroll)return;
    const int dy=pane.scroll-scroll;
    pane.scroll=scroll;

    // Scrolling moves existing rows. Batch the child positions and repaint only this viewport.
    settingsLayout=true;
    auto batch=BeginDeferWindowPos(16);
    bool complete=true;
    for(auto control=GetWindow(pane.window,GW_CHILD);batch&&control;control=GetWindow(control,GW_HWNDNEXT)){
        RECT bounds{};
        if(!GetWindowRect(control,&bounds)){complete=false;break;}
        MapWindowPoints(HWND_DESKTOP,pane.window,reinterpret_cast<POINT*>(&bounds),2);
        batch=DeferWindowPos(batch,control,nullptr,bounds.left,bounds.top+dy,0,0,
            SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
    }
    const bool moved=batch&&EndDeferWindowPos(batch)&&complete;
    settingsLayout=false;
    if(!moved){
        if(pane.window==storeBody.window)layoutStoreWindow();
        else layoutSettings();
        return;
    }

    for(auto& section:pane.sections)OffsetRect(&section,0,dy);
    for(auto& rule:pane.rules)OffsetRect(&rule,0,dy);
    OffsetRect(&pane.hero,0,dy);
    if(pane.window==settingsBody.window)updateSettingsHeaderRule();
    if(pane.window==storeBody.window)updateStoreHeaderRule();
    if(pane.window==settingsBody.window)layoutSettingChoices();
    paintSettings(pane.window);
    if(pane.window==settingsBody.window)paintSettings(settingsChoicePopup.window);
}

// The scroll bar of a list is that of Windows, which is white unless it is asked to be dark.
void App::themeSettingsList(HWND list) const {
    if(list&&!lightTheme()&&!highContrast())SetWindowTheme(list,L"DarkMode_Explorer",nullptr);
}

void App::ensureSettingVisible(HWND control) {
    if(settingsLayout||!control)return;
    const auto parent=GetParent(control);
    auto* pane=!parent?nullptr:parent==settingsNav.window?&settingsNav:parent==settingsBody.window?&settingsBody:
        parent==storeBody.window?&storeBody:nullptr;
    if(!pane)return;
    pane->motion={};
    RECT bounds{}, client{};
    GetWindowRect(control,&bounds);GetClientRect(parent,&client);
    MapWindowPoints(HWND_DESKTOP,parent,reinterpret_cast<POINT*>(&bounds),2);
    if(bounds.top<p(3))scrollSettings(*pane,pane->scroll+bounds.top-p(3));
    else if(bounds.bottom>client.bottom-p(3))scrollSettings(*pane,pane->scroll+bounds.bottom-client.bottom+p(3));
}

LRESULT App::settingsPaneMessage(SettingsPane& pane,UINT message,WPARAM w,LPARAM l) {
    const auto window=pane.window;
    if(message==WM_MOUSEWHEEL) {
        const int movement=-MulDiv(GET_WHEEL_DELTA_WPARAM(w),p(78),WHEEL_DELTA);
        if(pane.dragOffset>=0||!movement)return 0;
        RECT area{};GetClientRect(window,&area);
        pane.motion.push(pane.scroll,movement,std::max(0,pane.extent-height(area)),ui::SettingsScrollMotion::Clock::now());
        if(pane.motion.active()){
            const bool animate=animationsEnabled();
            if(animate)scheduleFrame();
            if(!animate||!frameArmed){
                const int target=pane.motion.target;
                pane.motion={};
                scrollSettings(pane,target);
            }
        }
        return 0;
    }
    const auto c=palette();
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT) {
        PAINTSTRUCT ps{};auto dc=BeginPaint(window,&ps);
        RECT client{};GetClientRect(window,&client);
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            const auto background=window==settingsNav.window?settingsPanel():settingsGround();
            const auto navTrack=settingsScrollTrack(pane);
            ui::fill(output,client,background);
            if(window==settingsNav.window&&settingsPlate.page>=0){
                const int top=static_cast<int>(std::lround(settingsPlate.drawn))-pane.scroll;
                const int left=p(frame::navEdge)-p(frame::panelInset+settingsNavInset);
                const int wide=settingsNavWidth()-(IsRectEmpty(&navTrack)?0:p(6));
                drawSettingsPlate(output,{left,top,left+wide,top+p(frame::navRow)});
            }
            for(const auto& section:pane.sections)if(RectVisible(output,&section))
                ui::card(output,section,p(frame::cardRadius),c.card,highContrast()?c.line:CLR_INVALID);
            if(RectVisible(output,&pane.hero))drawSettingsHero(output,pane.hero,pane.heroTile);
            const auto rule=highContrast()?c.line:ui::mix(c.card,c.line,.75);
            for(const auto& line:pane.rules)if(RectVisible(output,&line))ui::fill(output,line,rule);
            if(window!=settingsNav.window)
                for(auto edit=GetWindow(window,GW_CHILD);edit;edit=GetWindow(edit,GW_HWNDNEXT))
                    if(isClass(edit,L"EDIT"))drawSettingsEdit(output,edit,c);
            auto track=settingsScrollTrack(pane);
            if(!IsRectEmpty(&track)){
                // Only the thumb shows. It gets wider, on its track, for the hand that comes to take it.
                const bool dragging=pane.dragOffset>=0,taken=pane.scrollHover||dragging;
                InflateRect(&track,-p(taken?3:4),0);
                const auto thumb=settingsThumb(pane,track);
                if(taken)ui::card(output,track,width(track)/2,settingsInset(background));
                ui::card(output,thumb,width(thumb)/2,highContrast()?c.text:ui::mix(background,c.quiet,dragging?1:taken?.82:.5));
            }
        });
        EndPaint(window,&ps);
        return 0;
    }
    if(message==WM_COMMAND||message==WM_NOTIFY||message==WM_HSCROLL||message==WM_DRAWITEM||message==WM_MEASUREITEM) {
        if(message==WM_COMMAND&&(HIWORD(w)==BN_SETFOCUS||HIWORD(w)==EN_SETFOCUS)&&!storeBuilding)
            ensureSettingVisible(reinterpret_cast<HWND>(l));
        return SendMessageW(GetParent(window),message,w,l); // The settings or the store.
    }
    if(message==WM_CTLCOLOREDIT)return SendMessageW(GetParent(window),message,w,l);
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLORLISTBOX||
        message==WM_CTLCOLORBTN) {
        SetTextColor(reinterpret_cast<HDC>(w),c.text);SetBkColor(reinterpret_cast<HDC>(w),c.card);
        return reinterpret_cast<LRESULT>(cardBrush);
    }
    const POINT cursor{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    if(message==WM_LBUTTONDOWN){
        const auto track=settingsScrollTrack(pane);
        if(PtInRect(&track,cursor)){
            pane.motion={};
            const auto thumb=settingsThumb(pane,track);
            pane.dragOffset=PtInRect(&thumb,cursor)?cursor.y-thumb.top:height(thumb)/2;
            SetCapture(window);
            InvalidateRect(window,&track,FALSE);
            return settingsPaneMessage(pane,WM_MOUSEMOVE,MK_LBUTTON,l);
        }
        if(focusSettingsEditAt(window,cursor))return 0;
    }
    if(message==WM_MOUSEMOVE||message==WM_MOUSELEAVE||message==WM_CAPTURECHANGED){
        const auto track=settingsScrollTrack(pane);
        const bool hover=message==WM_MOUSEMOVE&&PtInRect(&track,cursor);
        if(hover!=pane.scrollHover||message==WM_CAPTURECHANGED){
            pane.scrollHover=hover;
            InvalidateRect(window,&track,FALSE);
            if(hover){
                TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,window,0};
                TrackMouseEvent(&tracking);
            }
        }
        if(message==WM_CAPTURECHANGED)pane.dragOffset=-1;
        if(message==WM_MOUSEMOVE&&pane.dragOffset>=0&&!IsRectEmpty(&track)){
            const auto thumb=settingsThumb(pane,track);
            const int travel=height(track)-height(thumb);
            const int range=pane.extent-height(track)-2*p(7);
            scrollSettings(pane,MulDiv(cursor.y-pane.dragOffset-track.top,range,std::max(1,travel)));
            return 0;
        }
    }
    if(message==WM_LBUTTONUP&&GetCapture()==window){ReleaseCapture();return 0;}
    return DefWindowProcW(window,message,w,l);
}
} // namespace dx
