#include "app/app.h"
#include "app/redraw_hold.h"
#include "app/tool/plugin_list_cache.h"
#include "app/tool/settings_choices.h"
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

static_assert(frame::fieldHeight==ui::controlHeight&&frame::navRow>=ui::hitTarget,
    "the settings window uses the shared sizes");
}

void App::buildSettings() {
    const auto makePane=[&](const wchar_t* title) {
        return CreateWindowExW(WS_EX_CONTROLPARENT,settingsPaneClass,title,
            WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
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
    settingsNav.window=makePane(uiText(L"カテゴリー").c_str());
    settingsBody.window=makePane(uiText(L"設定ページ").c_str());
    if(!settingsBody.window||!settingsNav.window)return;
    if(page!=settingsBuiltPage)settingsBody.scroll=0;
    // Leaving the page drops an open plugin editor: the page is not refreshed while one is open.
    if(page!=pluginsPage){
        pluginPage.editId.clear();
        pluginPage.detailId.clear();
        pluginPage.filter.clear();
        pluginPage.filterDraft.reset();
        leaveGallery();
    }
    if(pluginPage.editId.empty())pluginPage.editWidget.clear();
    // The plugins folder is read again when the page is opened or its files may have changed; what was read is
    // dropped when another page is shown.
    if(page!=pluginsPage||page!=settingsBuiltPage||pluginPage.stale)forgetPluginList();
    pluginPage.stale=false;
    settingsBuiltPage=page;
    settingsRows.clear();settingsLinks.clear();pluginFilterEdit=nullptr;
    pluginPage.sampleWindow=nullptr;pluginPage.sample.reset();
    // A page left when the debug menu was hidden in another way falls back to the first.
    if(page>=settingsPageCount())page=0;
    for(const auto& place:ui::settingsNavPlaces(settingsPageCount(),0,1,0))
        settingsLinks.push_back(button(settingsNav.window,uiText(pages[static_cast<size_t>(place.page)]).c_str(),nav+place.page,0,0,1));

    SettingsPageBuilder builder{*this};
    switch(page){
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
    case pluginsPage:builder.plugins();break;
    case launcherPage:builder.launcherSettings();break;
    case debugPage:builder.debug();break;
    }
    if(page==8)updateWeatherSettings();
    else layoutSettings();
}

// The gallery made again around its search box, which is not touched: a list can arrive while words are typed or
// composed in it, and the user may have left the box without searching.
void App::rebuildPluginPage() {
    const HWND box=pluginSearchBox();
    if(!box||toolType!=Tool::settings||toolClosing){buildTool();return;}
    closeSettingChoices(true);
    const HWND focused=GetFocus();
    const int focusId=IsChild(settingsBody.window,focused)?GetDlgCtrlID(focused):0;
    settingsBuilding=IsWindowVisible(tool);
    RedrawHold hold(settingsBody.window); // The pane stays on screen, unlike in buildTool(), where it is new.
    for(HWND child=GetWindow(settingsBody.window,GW_CHILD);child;){
        const HWND next=GetWindow(child,GW_HWNDNEXT);
        if(child!=box)DestroyWindow(child);
        child=next;
    }
    settingsBody.motion={};
    settingsRows.clear();pluginFilterEdit=nullptr;
    if(pluginPage.stale)forgetPluginList(); // As in buildSettings().
    pluginPage.stale=false;
    SettingsPageBuilder builder{*this};
    builder.kept=box;
    builder.plugins();
    if(pluginFilterEdit!=box)DestroyWindow(box); // The list is gone, and its box with it.
    layoutSettings();
    settingsBuilding=false;
    hold.release();
    RedrawWindow(settingsBody.window,nullptr,nullptr,
        RDW_INVALIDATE|RDW_FRAME|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    if(!focusId||(focused==box&&pluginFilterEdit==box))return;
    if(const auto control=GetDlgItem(settingsBody.window,focusId);control&&IsWindowEnabled(control)){
        SetFocus(control);
        ensureSettingVisible(control);
    }else SetFocus(tool); // As after a rebuild of the window; the caller may choose a neighbour.
}

void App::layoutSettings() {
    if(!tool||!settingsBody.window||!settingsNav.window||settingsLayout)return;
    settingsLayout=true;
    RECT toolArea{};GetClientRect(tool,&toolArea);
    const auto scale=[this](int value){return p(value);};
    const auto grid=ui::settingsGrid(scale);
    // Leave the window's native resize grips outside both clipped viewports.
    const int sidebar=p(frame::sidebar), header=p(frame::header), grip=p(7), foot=p(10);
    const int navLeft=p(frame::panelInset+settingsNavInset), navRight=p(frame::panelInset+frame::panelWidth-settingsNavInset);
    // While buildTool() replaces the page nothing may paint early: a list would draw its frame at once.
    const UINT redraw=settingsBuilding?SWP_NOREDRAW:0;
    auto move=[redraw](HWND control,int x,int y,int w,int h) {
        if(!control)return;
        const RECT next{x,y,x+std::max(1,w),y+std::max(1,h)};
        RECT previous{};GetWindowRect(control,&previous);
        MapWindowPoints(HWND_DESKTOP,GetParent(control),reinterpret_cast<POINT*>(&previous),2);
        // Copying old pixels while siblings move one by one picks up another control's image.
        if(!EqualRect(&previous,&next))SetWindowPos(control,nullptr,x,y,width(next),height(next),
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|redraw);
    };
    move(GetDlgItem(tool,setting+98),toolArea.right-p(40),p(12),p(frame::close),p(frame::close));
    // Keep the native EDIT one line tall and draw its padded frame in the parent.
    int lineHeight=p(20);
    if(const auto dc=GetDC(tool)){
        const auto previous=SelectObject(dc,editFont);
        TEXTMETRICW text{};
        if(GetTextMetricsW(dc,&text)&&text.tmHeight)lineHeight=text.tmHeight;
        SelectObject(dc,previous);
        ReleaseDC(tool,dc);
    }
    const auto placeEdit=[&](HWND control,const RECT& face,int leftPadding) {
        move(control,face.left+leftPadding,face.top+(height(face)-lineHeight)/2,
            width(face)-leftPadding-p(settingsFieldPadding),lineHeight);
    };
    placeEdit(find,{p(frame::navEdge),p(frame::searchTop),p(frame::navEdge)+settingsNavWidth(),
        p(frame::searchTop+frame::searchHeight)},p(settingsSearchPadding));
    move(settingsNav.window,navLeft,p(frame::navTop),navRight-navLeft,toolArea.bottom-p(frame::navTop)-p(frame::panelInset)-foot);
    move(settingsBody.window,sidebar+1,header,toolArea.right-sidebar-grip-1,toolArea.bottom-header-foot);
    RECT navArea{},mainArea{};
    GetClientRect(settingsNav.window,&navArea);GetClientRect(settingsBody.window,&mainArea);
    auto& navigation=settingsNav;
    auto& main=settingsBody;
    const auto clampScroll=[](SettingsPane& pane,int viewport) {
        const int limit=std::max(0,pane.extent-viewport);
        pane.scroll=std::clamp(pane.scroll,0,limit);
        if(pane.motion.target>limit)pane.motion={};
    };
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
    clampScroll(navigation,height(navArea));
    // The rows give the scroll bar its room only when there is one.
    const int navWidth=settingsNavWidth()-(navigation.extent>height(navArea)?p(6):0);
    for(size_t i=0;i<places.size()&&i<settingsLinks.size();++i)
        move(settingsLinks[i],p(frame::navEdge)-navLeft,places[i].top-navigation.scroll,navWidth,p(frame::navRow));
    moveSettingsPlate(selectedTop);

    const auto column=ui::settingsColumn(sidebar,toolArea.right,p(frame::margin),p(frame::contentWidest));
    const int left=column.left-sidebar-1, content=column.width;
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
    plans.reserve(settingsRows.size());stacked.reserve(settingsRows.size());
    for(const auto& row:settingsRows){
        int tall=p(row.height);
        // The module list shows every module where the page has the room, also one that is added back without
        // rebuilding, so that it needs no scroll bar. On a low screen it shows fewer whole rows, to stay in sight
        // together with its buttons.
        if(toolList&&!row.controls.empty()&&row.controls.front()==toolList){
            const int item=p(listItemHeight(setting+92));
            const int rows=std::clamp((height(mainArea)-2*grid.padY-p(64))/item,4,static_cast<int>(modules.size())-1);
            tall=rows*item+2*grid.padY;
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
    main.extent=stack.extent;
    clampScroll(main,height(mainArea));
    main.sections.clear();main.rules.clear();main.hero={};
    for(const auto& span:stack.cards)
        main.sections.push_back({left,span.from-main.scroll,left+content,span.to-main.scroll});
    for(const int rule:stack.rules)
        main.rules.push_back({left+grid.padX,rule-main.scroll,left+content-grid.padX,rule-main.scroll+1});
    for(size_t r=0;r<settingsRows.size();++r){
        const auto& row=settingsRows[r];
        const int y=stack.tops[r]-main.scroll;
        if(row.columns==SettingsColumns::hero){
            main.hero={left,y,left+content,y+plans[r].height};
            main.heroTile=static_cast<int>(reinterpret_cast<INT_PTR>(GetPropW(row.controls[1],settingTile)))-1;
        }
        for(size_t i=0;i<row.controls.size();++i){
            const auto control=row.controls[i];
            const auto& cell=plans[r].cells[i];
            const RECT box{left+cell.x,y+cell.y,left+cell.x+cell.width,y+cell.y+cell.height};
            if(isClass(control,L"EDIT"))placeEdit(control,box,p(settingsSearchBox(control)?settingsSearchPadding:settingsFieldPadding));
            else move(control,box.left,box.top,width(box),height(box));
        }
    }
    settingsLayout=false;
    layoutSettingChoices();
    updateSettingsHeaderRule();
    // Invalidating only a WS_CLIPCHILDREN pane would leave its controls unpainted.
    // Paint now: queued mouse input would otherwise delay WM_PAINT while the thumb is dragged.
    // While buildTool() replaces the page, it paints the whole window afterwards instead.
    for(const auto pane:{settingsBody.window,settingsNav.window})
        RedrawWindow(pane,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|(settingsBuilding?0:RDW_UPDATENOW));
    // The list is a sibling of the viewport. Repaint its frame and list after the rows move.
    if(settingsChoicePopup.window)
        RedrawWindow(settingsChoicePopup.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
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
    const RECT line{p(frame::sidebar)+1,p(frame::header)-1,32767,p(frame::header)};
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
    const bool turned=plate.page>=0&&plate.page!=page;
    // A slide under way turns from where it is; a new size of the list moves the plate at once.
    const double from=turned?settingsPlateTop():top;
    plate={page,from,top,0};
    if(!turned||!animationsEnabled())return;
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
    else if(settingsNav.window)
        RedrawWindow(settingsNav.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
}

void App::animateSettingsPlate() {
    if(!settingsPlate.start||!settingsNav.window){KillTimer(bar,settingsPlateTimer);settingsPlate.start=0;return;}
    if(motionSince(settingsPlate.start)>=ui::motion::change){KillTimer(bar,settingsPlateTimer);settingsPlate.start=0;}
    RedrawWindow(settingsNav.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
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
    return page==pluginsPage&&edit==pluginFilterEdit&&(id==galleryQueryField||id==pluginFilterField);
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
    if(!edit)return;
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
    if(find&&GetParent(find)==parent)return hit(find);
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
    if(!moved){layoutSettings();return;}

    for(auto& section:pane.sections)OffsetRect(&section,0,dy);
    for(auto& rule:pane.rules)OffsetRect(&rule,0,dy);
    OffsetRect(&pane.hero,0,dy);
    if(pane.window==settingsBody.window)updateSettingsHeaderRule();
    if(pane.window==settingsBody.window)layoutSettingChoices();
    RedrawWindow(pane.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|RDW_UPDATENOW);
    if(pane.window==settingsBody.window&&settingsChoicePopup.window)
        RedrawWindow(settingsChoicePopup.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
}

// The scroll bar of a list is that of Windows, which is white unless it is asked to be dark.
void App::themeSettingsList(HWND list) const {
    if(list&&!lightTheme()&&!highContrast())SetWindowTheme(list,L"DarkMode_Explorer",nullptr);
}

void App::ensureSettingVisible(HWND control) {
    if(settingsLayout||!control)return;
    const auto parent=GetParent(control);
    auto* pane=parent==settingsNav.window?&settingsNav:parent==settingsBody.window?&settingsBody:nullptr;
    if(!pane||!pane->window)return;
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
                const int top=static_cast<int>(std::lround(settingsPlateTop()))-pane.scroll;
                const int left=p(frame::navEdge)-p(frame::panelInset+settingsNavInset);
                const int wide=settingsNavWidth()-(IsRectEmpty(&navTrack)?0:p(6));
                drawSettingsPlate(output,{left,top,left+wide,top+p(frame::navRow)});
            }
            for(const auto& section:pane.sections)if(RectVisible(output,&section))
                ui::card(output,section,p(frame::cardRadius),c.card,highContrast()?c.line:CLR_INVALID);
            if(RectVisible(output,&pane.hero))drawSettingsHero(output,pane.hero);
            const auto rule=highContrast()?c.line:ui::mix(c.card,c.line,.75);
            for(const auto& line:pane.rules)if(RectVisible(output,&line))ui::fill(output,line,rule);
            if(window==settingsBody.window)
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
        if(message==WM_COMMAND&&(HIWORD(w)==BN_SETFOCUS||HIWORD(w)==EN_SETFOCUS))
            ensureSettingVisible(reinterpret_cast<HWND>(l));
        return SendMessageW(tool,message,w,l);
    }
    if(message==WM_CTLCOLOREDIT)return SendMessageW(tool,message,w,l);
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
