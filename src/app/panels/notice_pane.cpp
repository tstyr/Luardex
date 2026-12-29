#include "app/app.h"
#include "core/background.h"
#include "services/media_source.h"

namespace dx {
namespace {
constexpr wchar_t noticeClass[]=L"DesktopExtension.NoticePane";
constexpr wchar_t noticeProp[]=L"DesktopExtension.NoticePaneState";
constexpr UINT_PTR settleTimer=1;
constexpr int stackDuration=ui::motion::change;
// DIPs. The cards lie between the title and the line with the commands of the page.
constexpr int panelWide=430,listTop=52,listSide=12,listBottom=50,emptyHeight=88,barRoom=12;
constexpr int iconSide=32,closeInset=6,segmentWide=68;
constexpr UINT oneLine=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;

long long localTime(long long utc) {
    const FILETIME from{static_cast<DWORD>(utc),static_cast<DWORD>(static_cast<unsigned long long>(utc)>>32)};
    FILETIME to{};
    if(!FileTimeToLocalFileTime(&from,&to))return utc;
    return static_cast<long long>((static_cast<unsigned long long>(to.dwHighDateTime)<<32)|to.dwLowDateTime);
}
// A veil over what is already in the bitmap, as the plates of the other panels are.
void veil(HDC dc,RECT area,int radius,const ui::Plate& plate) {
    if(width(area)<=1||height(area)<=1)return;
    Gdiplus::Graphics graphics(dc);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    const auto x=static_cast<float>(area.left),y=static_cast<float>(area.top);
    const auto w=static_cast<float>(width(area)),h=static_cast<float>(height(area));
    const auto d=std::min({static_cast<float>(radius*2),w,h});
    Gdiplus::GraphicsPath shape;
    shape.AddArc(x,y,d,d,180,90);shape.AddArc(x+w-d,y,d,d,270,90);
    shape.AddArc(x+w-d,y+h-d,d,d,0,90);shape.AddArc(x,y+h-d,d,d,90,90);
    shape.CloseFigure();
    Gdiplus::SolidBrush brush(Gdiplus::Color(plate.alpha,GetRValue(plate.color),GetGValue(plate.color),GetBValue(plate.color)));
    graphics.FillPath(&brush,&shape);
}
}

int App::noticePaneHeight() const {
    const int most=std::max(p(160),static_cast<int>(height(screen.rcWork))*7/10-p(listTop+listBottom));
    const auto content=std::max(noticePane.content,noticePane.stackMotion.previousContent);
    return std::min(content>0?content:p(emptyHeight),most);
}

SIZE App::noticePanelSize() const {
    // layoutDropdown() scales this and takes the inset off.
    return {panelWide,listTop+MulDiv(noticePaneHeight(),1000,std::max(1,p(1000)))+1+listBottom+26};
}

void App::noticeWidgets() {
    static bool ready=false;
    if(!ready){
        WNDCLASSW type{};
        type.hInstance=instance();type.lpszClassName=noticeClass;type.lpfnWndProc=noticeProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"Notice list class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        ready=true;
    }
    auto& pane=noticePane;
    pane={};
    pane.window=CreateWindowExW(WS_EX_CONTROLPARENT,noticeClass,L"通知の一覧",WS_CHILD|WS_VISIBLE,
        p(listSide),p(listTop),p(panelWide-listSide),noticePaneHeight(),dropdown,nullptr,instance(),this);
    if(!pane.window){log(L"Notice list could not be created");return;}
    SetPropW(pane.window,noticeProp,&pane);
    // The backing window behind the clear pixels looks for the control under the pointer in here.
    SetPropW(pane.window,inputContainer,reinterpret_cast<HANDLE>(1));
    SetPropW(pane.window,ui::surfaceWheelControl,reinterpret_cast<HANDLE>(1));
    panelChildren.push_back(pane.window);
    pane.bar=child(pane.window,TRACKBAR_CLASSW,L"スクロール",0,0,0,1,1,TBS_VERT|TBS_NOTICKS,false);
    if(pane.bar)SetWindowSubclass(pane.bar,noticeSkin,0,reinterpret_cast<DWORD_PTR>(this));
    showNotices();
}

int App::noticeLines(const Notice& notice) {
    const auto [at,added]=noticePane.lines.try_emplace(keyOf(notice),0);
    if(added){
        const int room=p(panelWide-2*listSide-ui::space::m-iconSide-ui::space::m-ui::space::m);
        const int one=std::max(1,static_cast<int>(ui::textSize(L"あA",font).cy));
        // Far more than two lines hold: a long text need not be laid out to its end.
        at->second=(static_cast<int>(ui::textSize(noticeText(notice.body).substr(0,160),font,room).cy)+one/2)/one;
    }
    return at->second;
}

void App::updateNoticePanel() {
    if(noticePane.window&&noticeMode(snapshot)==NoticeMode::list){showNotices();return;}
    panelWidgets(true);
    layoutDropdown();
}

// Reads the notices again. What the pointer or the keyboard is on stays where it is.
void App::showNotices() {
    auto& pane=noticePane;
    if(!pane.window)return;
    if(pane.stackMotion.started)pane.stackMotion={};
    visibleNotices=noticeRows(snapshot,history);
    if(!history&&!visibleNotices.empty())noticeSeen=std::max(noticeSeen,visibleNotices.front().time);
    // Two lines are drawn only where both have room, so the font decides, not the usual 20.
    pane.line=std::max(p(20),(static_cast<int>(ui::textSize(L"あA\nあA",font,p(200)).cy)+1)/2);
    const auto sizes=NoticeSizes{p(30),p(36),p(ui::space::s),p(ui::space::m),p(17),p(21),pane.line,p(21),p(10)};
    auto next=noticeCells(visibleNotices,pane.expanded,!history,noticeFreshAfter,sizes,[&](const Notice& notice){return noticeLines(notice);});
    const auto focused=GetFocus();
    const auto held=std::find_if(pane.slots.begin(),pane.slots.end(),[&](const NoticeSlot& slot){return focused&&(slot.main==focused||slot.close==focused);});
    const std::wstring focusKey=held==pane.slots.end()?L"":held->key;
    const bool focusClose=held!=pane.slots.end()&&held->close==focused;
    const int focusAt=held==pane.slots.end()?-1:noticeAt(focusKey);
    std::wstring anchor,pointed;
    int pointedTop{};
    if(pane.hover>=0){
        const auto& cell=pane.cells[static_cast<size_t>(pane.hover)];
        anchor=pointed=cell.key;pointedTop=cell.top-pane.scroll;
    }
    else if(focusAt>=0)anchor=focusKey;
    else if(pane.scroll>0){
        const auto first=std::find_if(pane.cells.begin(),pane.cells.end(),[&](const NoticeCell& cell){return cell.top+cell.height>pane.scroll;});
        if(first!=pane.cells.end())anchor=first->key;
    }
    pane.scroll=noticeScrollKept(pane.cells,next,anchor,pane.scroll);
    const int focusNext=held==pane.slots.end()?-1:noticeFocus(next,focusKey,focusAt);
    const bool keyGone=focusNext>=0&&next[static_cast<size_t>(focusNext)].key!=focusKey;
    pane.cells=std::move(next);
    pane.content=noticeContent(pane.cells);
    pane.hover=-1;pane.hoverClose=false;
    // Those that left the list are not measured again.
    std::erase_if(pane.lines,[&](const auto& entry){
        return std::none_of(visibleNotices.begin(),visibleNotices.end(),[&](const Notice& notice){return keyOf(notice)==entry.first;});
    });
    requestNoticeIcons(visibleNotices);
    if(const auto all=GetDlgItem(dropdown,detail+noticeCloseAll)){
        const auto count=std::to_wstring(visibleNotices.size());
        SetWindowTextW(all,(history?L"履歴 "+count+L" 件を消去":count+L" 件をすべて閉じる").c_str());
        ShowWindow(all,visibleNotices.empty()?SW_HIDE:SW_SHOWNA);
    }
    layoutDropdown(); // Places the pane.
    layoutNotices();
    if(keyGone)focusNotice(focusNext,focusClose);
    // The list was too short to scroll: another card may lie under the pointer now.
    if(const int at=pointed.empty()?-1:noticeAt(pointed);at>=0&&pane.cells[static_cast<size_t>(at)].top-pane.scroll!=pointedTop)
        noticeDismissedAt=ticks();
    updateNoticeHover();
    InvalidateRect(pane.window,nullptr,FALSE);
}

int App::noticeAt(const std::wstring& key) const {
    for(size_t i=0;i<noticePane.cells.size();++i)if(noticePane.cells[i].key==key)return static_cast<int>(i);
    return -1;
}

void App::layoutNoticePanel(int w,int h) {
    if(!noticePane.window)return;
    SetWindowPos(noticePane.window,nullptr,p(listSide),p(listTop),w-p(listSide),std::max(p(40),h-p(listTop+listBottom)),
        SWP_NOACTIVATE|SWP_NOZORDER);
    const auto place=[&](int id,int x,int y,int wide,int high){
        if(const auto control=GetDlgItem(dropdown,detail+id))SetWindowPos(control,nullptr,x,y,wide,high,SWP_NOACTIVATE|SWP_NOZORDER);
    };
    const auto wide=[&](int id,int more){return ui::textWidth(windowText(GetDlgItem(dropdown,detail+id)),smallFont)+p(more);};
    const int seam=w-p(ui::panelInset+segmentWide);
    place(noticeNow,seam-p(segmentWide),p(14),p(segmentWide),p(ui::controlHeight));
    place(noticePast,seam,p(14),p(segmentWide),p(ui::controlHeight));
    place(5,p(listSide),h-p(42),wide(5,36),p(32));
    const int all=wide(noticeCloseAll,20);
    place(noticeCloseAll,w-p(listSide)-all,h-p(42),all,p(32));
}

RECT App::noticeCellArea(const NoticeCell& cell) const {
    RECT client{};
    GetClientRect(noticePane.window,&client);
    return {0,cell.top-noticePane.scroll,client.right-p(barRoom),cell.top-noticePane.scroll+cell.height};
}

// A stack says how many it closes, and so does the head of an opened one.
std::wstring App::noticeCloseLabel(const NoticeCell& cell) const {
    if(cell.kind==NoticeCell::Kind::card)return history?L"履歴から除く":L"通知を閉じる";
    return std::to_wstring(cell.members.size())+(history?L" 件を除く":L" 件を閉じる");
}

RECT App::noticeCloseArea(const NoticeCell& cell) const {
    const auto area=noticeCellArea(cell);
    const int side=p(ui::hitTarget),right=area.right-p(closeInset);
    const int wide=cell.kind==NoticeCell::Kind::card?side:ui::textWidth(noticeCloseLabel(cell),smallFont)+p(20);
    const int top=cell.kind==NoticeCell::Kind::head?(area.top+area.bottom-side)/2:area.top+p(closeInset);
    return {right-wide,top,right,top+side};
}

RECT App::noticeMainArea(const NoticeCell& cell) const {
    auto area=noticeCellArea(cell);
    if(cell.kind==NoticeCell::Kind::head){
        area.right=noticeCloseArea(cell).left-p(ui::space::xs);
        area.left=area.right-ui::textWidth(L"表示を減らす",smallFont)-p(20);
        const int middle=(area.top+area.bottom)/2;
        area.top=middle-p(ui::hitTarget)/2;area.bottom=area.top+p(ui::hitTarget);
    }
    return area;
}

// What a screen reader says of the cell.
std::wstring App::noticeName(const NoticeCell& cell) const {
    const auto& notice=visibleNotices[cell.members.front()];
    if(cell.kind==NoticeCell::Kind::head)return notice.app+L"、表示を減らす";
    std::wstring name=notice.app;
    for(const auto& part:{noticeText(notice.title),noticeText(notice.body),noticeTime(localTime(notice.time),localTime(noticeNow100ns()))})
        if(!part.empty())name+=L"、"+part;
    if(cell.kind==NoticeCell::Kind::stack)name+=L"、ほか "+std::to_wstring(cell.members.size()-1)+L" 件、すべて表示";
    else if(!notice.source.empty())name+=L"、アプリを開く";
    return name;
}

// Gives the cells in sight their controls. With 500 notices a control for each would be 1000 windows.
void App::layoutNotices() {
    auto& pane=noticePane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    const int view=static_cast<int>(height(client));
    pane.scroll=listScrollClamp(pane.scroll,pane.content,view);
    pane.arranging=true;
    const auto [first,last]=noticeWindow(pane.cells,pane.scroll,view);
    auto before=std::exchange(pane.slots,{});
    const auto busy=[&](const NoticeSlot& slot){
        const auto focus=GetFocus(),capture=GetCapture();
        return (focus&&(focus==slot.main||focus==slot.close))||(capture&&(capture==slot.main||capture==slot.close));
    };
    std::vector<size_t> wanted;
    for(size_t i=0;i<pane.cells.size();++i){
        if(pane.cells[i].kind==NoticeCell::Kind::section)continue;
        // The wheel can take the card with the focus out of sight; it keeps its controls.
        if((i>=first&&i<last)||std::any_of(before.begin(),before.end(),[&](const NoticeSlot& slot){return slot.key==pane.cells[i].key&&busy(slot);}))
            wanted.push_back(i);
    }
    std::vector<bool> kept(before.size());
    for(const auto i:wanted){
        const auto& cell=pane.cells[i];
        NoticeSlot slot{cell.key};
        for(size_t k=0;k<before.size();++k)if(!kept[k]&&before[k].key==cell.key){slot=before[k];kept[k]=true;break;}
        pane.slots.push_back(slot);
    }
    size_t spare=0;
    for(auto& slot:pane.slots)if(!slot.main){
        while(spare<before.size()&&(kept[spare]||busy(before[spare])))++spare;
        if(spare<before.size()){
            slot.main=before[spare].main;slot.close=before[spare].close;kept[spare++]=true;
            continue;
        }
        const auto make=[&]{
            const auto made=child(pane.window,L"BUTTON",L"",0,0,0,1,1,BS_OWNERDRAW|BS_NOTIFY|WS_TABSTOP,false);
            if(made)SetWindowSubclass(made,noticeSkin,0,reinterpret_cast<DWORD_PTR>(this));
            return made;
        };
        slot.close=make();slot.main=make();
    }
    HWND after=HWND_TOP; // Tab follows the cards. The close button lies on its card, so it comes first.
    for(size_t k=0;k<pane.slots.size();++k){
        auto& slot=pane.slots[k];
        const auto& cell=pane.cells[wanted[k]];
        const auto place=[&](HWND control,const RECT& box,const std::wstring& caption){
            if(!control)return;
            if(windowText(control)!=caption)SetWindowTextW(control,caption.c_str());
            SetWindowPos(control,after,box.left,box.top,static_cast<int>(width(box)),static_cast<int>(height(box)),
                SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW|SWP_SHOWWINDOW);
            after=control;
        };
        const auto& app=visibleNotices[cell.members.front()].app;
        place(slot.close,noticeCloseArea(cell),app+L"、"+noticeCloseLabel(cell));
        place(slot.main,noticeMainArea(cell),noticeName(cell));
    }
    const bool lost=[&]{
        for(size_t k=0;k<before.size();++k)if(!kept[k]&&busy(before[k])&&GetFocus()!=nullptr)return true;
        return false;
    }();
    if(lost)SetFocus(dropdown); // showNotices() passes it on.
    for(size_t k=0;k<before.size();++k)if(!kept[k])for(const auto control:{before[k].main,before[k].close})if(control)DestroyWindow(control);
    if(pane.bar)SetWindowPos(pane.bar,nullptr,client.right-p(barRoom),0,p(barRoom),view,
        SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS|SWP_NOREDRAW|(pane.content>view?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    pane.arranging=false;
}

void App::scrollNotices(int to) {
    auto& pane=noticePane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    if(pane.stackMotion.started)finishNoticeStack();
    GetClientRect(pane.window,&client);
    to=listScrollClamp(to,pane.content,static_cast<int>(height(client)));
    if(to==pane.scroll)return;
    UpdateWindow(pane.window); // What waits to be drawn is still meant for the old place.
    const int moved=pane.scroll-to;
    pane.scroll=to;
    hideTip(trayTip);
    layoutNotices();
    // As in the list of the control panel: what stays in sight is moved, and drawn afresh once it rests.
    const RECT cards{0,0,client.right-p(barRoom),client.bottom},edge{client.right-p(barRoom),0,client.right,client.bottom};
    ScrollWindowEx(pane.window,0,moved,&cards,&cards,nullptr,nullptr,SW_INVALIDATE);
    InvalidateRect(pane.window,&edge,FALSE);
    SetTimer(pane.window,settleTimer,150,nullptr);
    updateNoticeHover();
}

void App::focusNotice(int at,bool close) {
    auto& pane=noticePane;
    if(at<0||at>=static_cast<int>(pane.cells.size()))return;
    RECT client{};
    GetClientRect(pane.window,&client);
    const auto cell=pane.cells[static_cast<size_t>(at)];
    scrollNotices(listScrollTo(pane.scroll,static_cast<int>(height(client)),cell.top,cell.height));
    for(const auto& slot:pane.slots)if(slot.key==cell.key){SetFocus(close?slot.close:slot.main);return;}
}

int App::noticeOf(HWND control,bool* close) const {
    for(const auto& slot:noticePane.slots)if(control&&(slot.main==control||slot.close==control)){
        if(close)*close=slot.close==control;
        return noticeAt(slot.key);
    }
    return -1;
}

void App::dismissNotices(const std::vector<size_t>& rows) {
    if(!services)return;
    std::vector<NoticeKey> keys;
    for(const auto row:rows)if(row<visibleNotices.size())keys.push_back(keyOf(visibleNotices[row]));
    if(keys.empty())return;
    if(history)services->removeFromHistory(keys);
    else services->closeNotifications(keys);
}

// x, y: where to say that it did not work, in pixels of the screen.
void App::openNotice(const std::wstring& source,int x,int y) {
    if(source.empty())return;
    // Windows gives no way to what the notice is about, only to the app. The notice stays for that reason.
    if(showMediaSource(source,L"")){setPanel(Panel::closed);return;}
    trayTip.lines[0]=L"アプリを開けませんでした";trayTip.lines[1].clear();
    placeTip(trayTip,x,y,p(290));
}

void App::pressNotice(HWND control) {
    auto& pane=noticePane;
    bool close{};
    const int at=noticeOf(control,&close);
    if(at<0)return;
    const auto cell=pane.cells[static_cast<size_t>(at)]; // The list may change at once.
    if(pane.stackMotion.started)finishNoticeStack();
    if(close){
        const auto now=ticks();
        if(noticeDismissRepeated(noticeDismissedAt,now,GetDoubleClickTime()))return;
        noticeDismissedAt=now;
        dismissNotices(cell.members);
        return;
    }
    if(cell.kind==NoticeCell::Kind::card){
        auto area=noticeCellArea(cell);
        MapWindowPoints(pane.window,nullptr,reinterpret_cast<POINT*>(&area),2);
        openNotice(visibleNotices[cell.members.front()].source,(area.left+area.right)/2,area.bottom-p(4));
        return;
    }
    const bool opening=cell.kind==NoticeCell::Kind::stack;
    const bool animate=animationsEnabled()&&!highContrast()&&!pane.barDragging&&!dropdownVisual.motion.started;
    const auto before=animate?pane.cells:std::vector<NoticeCell>{};
    const int previousScroll=pane.scroll,previousContent=pane.content;
    if(animate)pane.stackMotion.previousContent=previousContent;
    if(opening)pane.expanded.insert(cell.group);
    else pane.expanded.erase(cell.group);
    const bool focused=GetFocus()==control;
    showNotices();
    if(focused)focusNotice(noticeAt((opening?L"head\n":L"stack\n")+cell.group));
    if(animate){
        auto offsets=noticeStackOffsets(before,pane.cells,cell,previousScroll,pane.scroll,p(ui::space::xs));
        if(std::any_of(offsets.begin(),offsets.end(),[](int offset){return offset!=0;})){
            pane.stackMotion={ticks(),previousContent,std::move(offsets)};
            scheduleFrame();
            if(!frameArmed)finishNoticeStack();
        }else{
            pane.stackMotion={};
            layoutDropdown();
        }
    }
}

void App::animateNoticeStack() {
    auto& pane=noticePane;
    if(!pane.stackMotion.started||!pane.window)return;
    if(!animationsEnabled()||!IsWindowVisible(pane.window)||ticks()-pane.stackMotion.started>=stackDuration){
        finishNoticeStack();
        return;
    }
    InvalidateRect(pane.window,nullptr,FALSE);
}

void App::finishNoticeStack() {
    auto& pane=noticePane;
    if(!pane.stackMotion.started)return;
    pane.stackMotion={};
    if(!pane.window)return;
    layoutDropdown();
    layoutNotices();
    updateNoticeHover();
    InvalidateRect(pane.window,nullptr,FALSE);
}

bool App::noticeKey(const MSG& msg) {
    auto& pane=noticePane;
    if(!pane.window||msg.message!=WM_KEYDOWN)return false;
    bool close{};
    const int at=noticeOf(msg.hwnd,&close);
    if(at<0){
        // From the panel itself the arrow leads into the list.
        if(msg.hwnd!=dropdown||msg.wParam!=VK_DOWN||pane.cells.empty())return false;
        focusNotice(noticeStep(pane.cells,-1,1));
    }else switch(msg.wParam){
    case VK_UP:focusNotice(noticeStep(pane.cells,at,-1));break;
    case VK_DOWN:focusNotice(noticeStep(pane.cells,at,1));break;
    case VK_HOME:focusNotice(noticeStep(pane.cells,-1,1));break;
    case VK_END:focusNotice(static_cast<int>(pane.cells.size())-1);break;
    case VK_RIGHT:focusNotice(at,true);break;
    case VK_LEFT:focusNotice(at);break;
    case VK_DELETE:{
        const auto cell=pane.cells[static_cast<size_t>(at)];
        if(!(msg.lParam&(1LL<<30)))dismissNotices(cell.members);
        break;
    }
    // IsDialogMessage would send Enter to the default command of the panel.
    case VK_RETURN:if(!(msg.lParam&(1LL<<30)))pressNotice(msg.hwnd);return true;
    default:return false;
    }
    SendMessageW(dropdown,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    return true;
}

bool App::noticeMenu(HWND control,LPARAM position) {
    auto& pane=noticePane;
    int at=noticeOf(control);
    POINT point{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
    if(at<0&&position!=-1){
        POINT inside=point;
        ScreenToClient(pane.window,&inside);
        for(size_t i=0;i<pane.cells.size();++i){
            const auto area=noticeCellArea(pane.cells[i]);
            if(pane.cells[i].kind!=NoticeCell::Kind::section&&PtInRect(&area,inside))at=static_cast<int>(i);
        }
    }
    if(at<0)return false;
    const auto cell=pane.cells[static_cast<size_t>(at)];
    if(position==-1){
        auto area=noticeCellArea(cell);
        MapWindowPoints(pane.window,nullptr,reinterpret_cast<POINT*>(&area),2);
        point={area.left+p(ui::space::l),area.top+p(ui::space::xxl)};
    }
    // The list can change while the menu is open, so what it acts on is noted by key.
    std::vector<NoticeKey> keys;
    for(const auto row:cell.members)keys.push_back(keyOf(visibleNotices[row]));
    const auto notice=visibleNotices[cell.members.front()];
    const bool past=history;
    enum : UINT { open=1,close,quiet,settings };
    const bool isQuiet=noticeQuiet(cfg.quietNotices,notice);
    SurfaceMenu menu(palette().card);
    menu.add(open,L"アプリを開く",!notice.source.empty());
    menu.add(close,noticeCloseLabel(cell));
    menu.rule();
    menu.add(quiet,isQuiet?L"このアプリの新着を表示する":L"このアプリの新着を表示しない");
    menu.add(settings,L"Windows の通知設定");
    const auto owner=pane.window;
    SetForegroundWindow(dropdown);
    const UINT choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,0,owner,nullptr);
    if(choice==open)openNotice(notice.source,point.x,point.y);
    if(choice==close&&services){if(past)services->removeFromHistory(keys);else services->closeNotifications(keys);}
    if(choice==quiet&&!toggleQuiet(notice))
        MessageBoxW(dropdown,L"新着を表示しないアプリは 32 個までです。",L"通知センター",MB_OK|MB_ICONINFORMATION);
    if(choice==settings&&launchTarget(L"ms-settings:notifications"))setPanel(Panel::closed);
    return true;
}

// False when the list of quiet apps is full.
bool App::toggleQuiet(const Notice& notice) {
    const auto entry=quietEntry(notice);
    if(!std::erase_if(cfg.quietNotices,[&](const std::wstring& other){return sameQuietApp(entry,other);})){
        if(cfg.quietNotices.size()>=quietNoticeLimit)return false;
        cfg.quietNotices.push_back(entry);
    }
    settingsChanged();
    if(tool&&toolType==Tool::settings&&page==7)buildTool();
    return true;
}

void App::drawNoticeBanner(HDC dc) {
    const auto c=palette();
    const auto& notice=banner.notice;
    const auto line=[&](std::wstring_view value,int left,int y,int right,int high,HFONT face,COLORREF color,UINT flags=0){
        ui::label(dc,value,dropdownContent({left,p(y),right,p(y+high)}),face,color,oneLine|flags);
    };
    const RECT sign=dropdownContent({p(12),p(12),p(12+iconSide),p(12+iconSide)});
    paintOnDropdown(dc,sign,sign,[&](HDC out,RECT r){drawNoticeIcon(out,r,notice.source);});
    const int left=p(56),right=static_cast<int>(width(dropdownVisual.bounds))-p(ui::space::l);
    const auto more=banner.more?L"ほか "+std::to_wstring(banner.more)+L" 件":std::wstring{};
    const int count=more.empty()?0:ui::textWidth(more,smallFont)+1;
    line(notice.app,left,9,right-count-(count?p(ui::space::s):0),20,smallFont,c.accent);
    if(count)line(more,right-count,9,right,20,smallFont,c.quiet,DT_RIGHT);
    // Without a title the text takes its place. Hidden, there is a word for it: an empty line looks like a fault.
    const auto body=cfg.hideNoticeText&&!notice.body.empty()?std::wstring(L"本文は表示しない設定です"):noticeText(notice.body);
    line(notice.title.empty()?body:noticeText(notice.title),left,29,right,24,bold,c.text);
    if(!notice.title.empty())line(body,left,54,right,25,font,c.quiet);
}

// The pointer may be over drawn pixels, a control or the backing window, so the card follows its position.
void App::updateNoticeHover() {
    auto& pane=noticePane;
    if(!pane.window)return;
    POINT at{};
    GetCursorPos(&at);
    const auto top=WindowFromPoint(at);
    int next=-1;
    bool close=false;
    if(top==pane.window||GetParent(top)==pane.window||dropdownSurface.isInputWindow(top)){
        RECT client{};
        GetClientRect(pane.window,&client);
        ScreenToClient(pane.window,&at);
        if(PtInRect(&client,at))for(size_t i=0;i<pane.cells.size();++i){
            if(pane.cells[i].kind==NoticeCell::Kind::section)continue;
            const auto area=noticeCellArea(pane.cells[i]);
            if(!PtInRect(&area,at))continue;
            const auto button=noticeCloseArea(pane.cells[i]);
            next=static_cast<int>(i);close=PtInRect(&button,at)!=FALSE;
        }
    }
    if(next==pane.hover&&close==pane.hoverClose)return;
    const int previous=std::exchange(pane.hover,next);
    pane.hoverClose=close;
    if(previous!=next)hideTip(trayTip);
    for(const int cell:{previous,next})if(cell>=0&&cell<static_cast<int>(pane.cells.size())){
        const auto area=noticeCellArea(pane.cells[static_cast<size_t>(cell)]);
        InvalidateRect(pane.window,&area,FALSE);
    }
}

void App::requestNoticeIcons(const std::vector<Notice>& notices) {
    std::vector<std::wstring> wanted;
    {
        std::lock_guard held(noticeIcons->lock);
        noticeIcons->owner=bar;
        for(const auto& notice:notices)
            if(!notice.source.empty()&&noticeIcons->ready.try_emplace(notice.source).second)wanted.push_back(notice.source);
    }
    if(wanted.empty())return;
    const int side=p(iconSide);
    if(!runInBackground(L"notice icons",[state=noticeIcons,wanted=std::move(wanted),side]{
        const bool apartment=SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED));
        {
            DockImages images;
            for(const auto& source:wanted){
                {
                    std::lock_guard guard(state->lock);
                    if(!state->owner||!state->ready.contains(source))break; // The panel was closed.
                }
                auto image=std::make_shared<DockImages::Image>(images.load(L"shell:AppsFolder\\"+source,side));
                std::lock_guard guard(state->lock);
                const auto at=state->ready.find(source);
                if(!state->owner||at==state->ready.end())break;
                if(!image->pixels)continue;
                at->second=std::move(image);
                PostMessageW(state->owner,noticeIconsReady,0,0);
            }
        }
        if(apartment)CoUninitialize();
    }))log(L"Notice icons unavailable");
}

void App::releaseNoticeIcons() {
    std::lock_guard held(noticeIcons->lock);
    noticeIcons->ready.clear();
    if(exiting)noticeIcons->owner=nullptr;
}

void App::drawNoticeIcon(HDC dc,RECT area,const std::wstring& source) const {
    std::shared_ptr<const DockImages::Image> image;
    {
        std::lock_guard held(noticeIcons->lock);
        if(const auto at=noticeIcons->ready.find(source);at!=noticeIcons->ready.end())image=at->second;
    }
    if(image&&DockImages::draw(dc,area,*image))return;
    const int inset=static_cast<int>(width(area))*3/16;
    InflateRect(&area,-inset,-inset);
    ui::icon(dc,Glyph::bell,area,palette().accent);
}

// r starts at the origin and lies over the colours behind the cell.
void App::drawNoticeCell(HDC dc,RECT r,size_t at) const {
    const auto c=palette();
    const auto& pane=noticePane;
    const auto& cell=pane.cells[at];
    using Kind=NoticeCell::Kind;
    if(cell.kind==Kind::section){
        ui::label(dc,cell.key==L"section\nfresh"?L"新着":L"以前",{p(ui::rowInset),r.top+p(4),r.right,r.bottom-p(2)},smallFont,c.quiet,oneLine);
        return;
    }
    const auto& notice=visibleNotices[cell.members.front()];
    const auto origin=noticeCellArea(cell);
    const auto shift=[&](RECT box){OffsetRect(&box,-origin.left,-origin.top);return box;};
    const auto slot=std::find_if(pane.slots.begin(),pane.slots.end(),[&](const NoticeSlot& item){return item.key==cell.key;});
    const auto focusOn=[&](bool close){
        if(slot==pane.slots.end())return false;
        const auto control=close?slot->close:slot->main;
        return control&&GetFocus()==control&&!(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    };
    const bool hot=!pane.stackMotion.started&&static_cast<int>(at)==pane.hover,focusMain=focusOn(false),focusClose=focusOn(true);
    const auto close=shift(noticeCloseArea(cell));
    const int pill=p(ui::hitTarget)/2;
    if(cell.kind==Kind::head){
        const auto less=shift(noticeMainArea(cell));
        ui::label(dc,notice.app,{p(ui::rowInset),r.top,less.left-p(ui::space::s),r.bottom},headline,c.text,oneLine);
        if((hot&&pane.hoverClose)||focusClose)ui::card(dc,close,pill,hot&&pane.hoverClose?c.hover:CLR_INVALID,focusClose?c.focus:CLR_INVALID);
        if(focusMain)ui::card(dc,less,pill,CLR_INVALID,c.focus);
        ui::label(dc,L"表示を減らす",less,smallFont,c.quiet,oneLine|DT_CENTER);
        ui::label(dc,noticeCloseLabel(cell),close,smallFont,c.accent,oneLine|DT_CENTER);
        return;
    }
    const auto group=controlPlate({0,0,1,1},cardCorner(),ControlVeil::group),over=controlPlate({0,0,1,1},cardCorner(),ControlVeil::hover);
    const int radius=p(cardCorner()),peek=cell.kind==Kind::stack?p(10):0;
    RECT card=r;
    card.bottom-=peek;
    if(peek)for(int depth=2;depth>=1;--depth){
        // Only what shows below the card: the card itself is a veil.
        const int inset=p(10)*depth,reach=peek*depth/2,from=card.bottom+(depth==2?peek/2:0);
        const int saved=SaveDC(dc);
        IntersectClipRect(dc,0,from,r.right,card.bottom+reach);
        const RECT behind{r.left+inset,card.bottom-2*radius,r.right-inset,card.bottom+reach};
        const int inner=ui::innerRadius(radius,inset,1);
        if(highContrast())ui::card(dc,behind,inner,c.card,c.line);
        else{veil(dc,behind,inner,group);if(depth==1)veil(dc,behind,inner,group);}
        RestoreDC(dc,saved);
    }
    veil(dc,card,radius,group);
    if(hot)veil(dc,card,radius,over);
    if(focusMain||highContrast())ui::card(dc,card,radius,CLR_INVALID,focusMain?c.focus:c.line);
    const int left=p(ui::space::m),pad=p(ui::space::m);
    drawNoticeIcon(dc,{left,pad,left+p(iconSide),pad+p(iconSide)},notice.source);
    const int x=left+p(iconSide)+p(ui::space::m),right=card.right-pad;
    const bool closable=hot||focusMain||focusClose;
    const auto time=noticeTime(localTime(notice.time),localTime(noticeNow100ns()));
    const int timeWide=ui::textWidth(time,smallFont)+1;
    int y=pad;
    // The button takes the place of the time.
    const int nameEnd=closable?close.left-p(ui::space::s):right-timeWide-p(ui::space::s);
    ui::label(dc,notice.app,{x,y,nameEnd,y+p(17)},smallFont,c.quiet,oneLine);
    if(!closable)ui::label(dc,time,{right-timeWide,y,right,y+p(17)},smallFont,c.quiet,oneLine|DT_RIGHT);
    y+=p(17);
    const auto title=noticeText(notice.title);
    if(!notice.title.empty()){
        ui::label(dc,title,{x,y,closable?close.left-p(ui::space::s):right,y+p(21)},bold,c.text,oneLine);
        y+=p(21);
    }
    if(cell.lines){
        ui::label(dc,noticeText(notice.body),{x,y,right,y+cell.lines*pane.line},font,c.quiet,cell.lines>1?DT_WORDBREAK|DT_END_ELLIPSIS:oneLine);
        y+=cell.lines*pane.line;
    }
    if(cell.kind==Kind::stack){
        const auto more=L"ほか "+std::to_wstring(cell.members.size()-1)+L" 件";
        const RECT line{x,y+p(4),right,y+p(21)};
        ui::label(dc,more,line,smallFont,c.accent,oneLine);
        ui::icon(dc,Glyph::chevronDown,symbolAt(x+ui::textWidth(more,smallFont)+p(4),(line.top+line.bottom-p(12))/2,p(12)),c.accent);
    }
    if(closable){
        const bool on=hot&&pane.hoverClose;
        ui::card(dc,close,pill,on?c.track:chipColor(),focusClose?c.focus:chipEdge());
        if(cell.kind==Kind::card)ui::icon(dc,Glyph::close,symbolAt((close.left+close.right-p(12))/2,(close.top+close.bottom-p(12))/2,p(12)),c.text);
        else ui::label(dc,noticeCloseLabel(cell),close,smallFont,c.text,oneLine|DT_CENTER);
    }
}

void App::paintNotices(HDC dc) {
    auto& pane=noticePane;
    RECT client{};
    GetClientRect(pane.window,&client);
    const auto draw=[&](const RECT& area,const std::function<void(HDC,RECT)>& paint){
        RECT surface=area;
        if(!ui::LabelLog::current()&&!RectVisible(dc,&area))return;
        MapWindowPoints(pane.window,dropdown,reinterpret_cast<POINT*>(&surface),2);
        paintOnDropdown(dc,area,surface,paint);
        ExcludeClipRect(dc,area.left,area.top,area.right,area.bottom);
    };
    const int saved=SaveDC(dc);
    if(pane.content>height(client))draw({client.right-p(barRoom),0,client.right,client.bottom},[&](HDC out,RECT r){
        const auto thumb=listThumb(pane.scroll,pane.content,static_cast<int>(height(r)),p(28));
        const int wide=p(pane.barDragging?6:4),x=(r.right-wide)/2;
        ui::card(out,{x,thumb.top,x+wide,thumb.top+thumb.height},wide/2,ui::mix(palette().quiet,palette().base,pane.barDragging?0:.35));
    });
    const auto& motion=pane.stackMotion;
    const double remaining=motion.started?1.-ui::ease(std::clamp(double(ticks()-motion.started)/stackDuration,0.,1.)):0.;
    for(size_t i=0;i<pane.cells.size();++i){
        auto area=noticeCellArea(pane.cells[i]);
        if(i<motion.from.size())OffsetRect(&area,0,static_cast<int>(std::lround(motion.from[i]*remaining)));
        if(area.bottom<=0||area.top>=client.bottom)continue;
        draw(area,[&](HDC out,RECT r){drawNoticeCell(out,r,i);});
    }
    if(pane.cells.empty())draw(client,[&](HDC out,RECT r){
        r.right-=p(barRoom);
        ui::label(out,history?L"履歴はありません":L"通知はありません",r,font,palette().quiet,oneLine|DT_CENTER);
    });
    ui::fill(dc,client,dropdownGlass?paintKey:palette().base);
    RestoreDC(dc,saved);
}

LRESULT CALLBACK App::noticeProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    auto* pane=static_cast<NoticePane*>(GetPropW(hwnd,noticeProp));
    if(!self||!pane)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(hwnd,&ps);
        self->paintNotices(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINTCLIENT:self->paintNotices(reinterpret_cast<HDC>(w));return 0;
    case WM_SIZE:self->layoutNotices();return 0;
    case WM_GETOBJECT:return self->answerAutomation(hwnd,w,l).value_or(0);
    case WM_MEASUREITEM:
        if(auto* item=reinterpret_cast<MEASUREITEMSTRUCT*>(l);item&&item->CtlType==ODT_MENU&&item->itemData)self->measureMenuItem(*item,false);
        return TRUE;
    case WM_DRAWITEM: // The cards are drawn as a whole; only the menu asks for its rows.
        if(const auto* item=reinterpret_cast<DRAWITEMSTRUCT*>(l);item&&item->CtlType==ODT_MENU&&item->itemData)self->drawMenuItem(*item,false);
        return TRUE;
    case WM_CONTEXTMENU:
        if(pane->stackMotion.started){self->finishNoticeStack();return 0;}
        if(self->noticeMenu(reinterpret_cast<HWND>(w),l))return 0;
        break;
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&tracking);
        self->updateNoticeHover();
        return 0;
    }
    case WM_MOUSELEAVE:self->updateNoticeHover();return 0;
    case WM_MOUSEWHEEL:
        if(!pane->barDragging)self->scrollNotices(pane->scroll-MulDiv(GET_WHEEL_DELTA_WPARAM(w),self->p(63),WHEEL_DELTA));
        return 0;
    case WM_TIMER:
        KillTimer(hwnd,w);
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    case WM_COMMAND:
        if(l&&buttonPressed(HIWORD(w)))self->pressNotice(reinterpret_cast<HWND>(l));
        return 0;
    case WM_NCDESTROY:
        for(const auto prop:{noticeProp,inputContainer,ui::surfaceWheelControl})RemovePropW(hwnd,prop);
        *pane={};
        self->hideTip(self->trayTip);
        break;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

// The buttons and the scroll bar: they take the input, and the pane draws what they stand for.
LRESULT CALLBACK App::noticeSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& pane=app.noticePane;
    const auto redraw=[&]{
        const int at=app.noticeOf(hwnd);
        if(at<0)return;
        const auto area=app.noticeCellArea(pane.cells[static_cast<size_t>(at)]);
        InvalidateRect(pane.window,&area,FALSE);
    };
    switch(msg){
    case WM_GETOBJECT:
        if(const auto answer=app.answerAutomation(hwnd,w,l))return *answer;
        break;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:ValidateRect(hwnd,nullptr);return 0;
    case WM_PRINT:case WM_PRINTCLIENT:return 0;
    case WM_MOUSEWHEEL:return SendMessageW(GetParent(hwnd),msg,w,l);
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd,noticeSkin,key);
        return DefSubclassProc(hwnd,msg,w,l);
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        if(pane.stackMotion.started){app.finishNoticeStack();return 0;}
        // The outline of the focus is for the keyboard.
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        app.hideTip(app.trayTip);
        break;
    case WM_MOUSEMOVE:case WM_MOUSELEAVE:
        if(msg==WM_MOUSEMOVE){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
        }
        if(GetCapture()!=hwnd)app.updateNoticeHover();
        break;
    }
    if(hwnd==pane.bar){
        RECT area{};
        GetClientRect(hwnd,&area);
        const int view=static_cast<int>(height(area)),least=app.p(28),y=GET_Y_LPARAM(l);
        switch(msg){
        case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
            const auto thumb=listThumb(pane.scroll,pane.content,view,least);
            if(!thumb.height)return 0;
            // A press beside the thumb brings it there, and the drag goes on from that place.
            pane.barGrab=y>=thumb.top&&y<thumb.top+thumb.height?y-thumb.top:thumb.height/2;
            pane.barDragging=true;
            SetCapture(hwnd);
            app.scrollNotices(listScrollAtThumb(y-pane.barGrab,pane.content,view,least));
            InvalidateRect(pane.window,nullptr,FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if(pane.barDragging)app.scrollNotices(listScrollAtThumb(y-pane.barGrab,pane.content,view,least));
            return 0;
        case WM_LBUTTONUP:case WM_CANCELMODE:
            if(GetCapture()==hwnd)ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            // An update that came during the drag follows with the next tick (refreshNoticePanel).
            pane.barDragging=false;
            InvalidateRect(pane.window,nullptr,FALSE);
            return 0;
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(!IsWindow(hwnd))return result;
    // The focus moved by the keyboard has to be seen; a pressed control already is.
    if(msg==WM_SETFOCUS&&!pane.arranging&&!(GetKeyState(VK_LBUTTON)&0x8000))if(const int at=app.noticeOf(hwnd);at>=0){
        const auto& cell=pane.cells[static_cast<size_t>(at)];
        RECT client{};
        GetClientRect(pane.window,&client);
        app.scrollNotices(listScrollTo(pane.scroll,static_cast<int>(height(client)),cell.top,cell.height));
    }
    if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_UPDATEUISTATE)redraw();
    return result;
}
} // namespace dx
