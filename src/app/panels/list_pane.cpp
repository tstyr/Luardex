#include "app/app.h"

namespace dx {
namespace {
constexpr wchar_t listClass[]=L"DesktopExtension.ListPane";
constexpr wchar_t listProp[]=L"DesktopExtension.ListPaneState";
constexpr UINT_PTR nameTimer=1,settleTimer=2;
// DIPs. The list lies between the title and the line with the page's own commands.
constexpr int listWidth=430,listTop=52,listSide=12,listBottom=50,emptyHeight=88,barRoom=12;
}

int App::listPaneHeight() const {
    const int most=std::max(p(160),static_cast<int>(height(screen.rcWork))*7/10-p(listTop+listBottom));
    return std::min(listPane.content>0?listPane.content:p(emptyHeight),most);
}

SIZE App::listPanelSize() const {
    // layoutDropdown() scales this and takes the inset off.
    return {listWidth,listTop+MulDiv(listPaneHeight(),1000,std::max(1,p(1000)))+1+listBottom+26};
}

void App::listWidgets(const wchar_t* title) {
    static bool ready=false;
    if(!ready){
        WNDCLASSW type{};
        type.hInstance=instance();type.lpszClassName=listClass;type.lpfnWndProc=listPaneProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"List class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        ready=true;
    }
    auto& pane=listPane;
    pane={};
    pane.window=CreateWindowExW(WS_EX_CONTROLPARENT,listClass,title,WS_CHILD|WS_VISIBLE,
        p(listSide),p(listTop),p(listWidth-2*listSide),listPaneHeight(),dropdown,nullptr,instance(),this);
    if(!pane.window){log(L"List could not be created");return;}
    SetPropW(pane.window,listProp,&pane);
    // The backing window behind the clear pixels looks for the control under the pointer in here.
    SetPropW(pane.window,inputContainer,reinterpret_cast<HANDLE>(1));
    SetPropW(pane.window,ui::surfaceWheelControl,reinterpret_cast<HANDLE>(1));
    panelChildren.push_back(pane.window);
    pane.bar=child(pane.window,TRACKBAR_CLASSW,L"スクロール",0,0,0,1,1,TBS_VERT|TBS_NOTICKS,false);
    if(pane.bar)SetWindowSubclass(pane.bar,listPaneSkin,0,reinterpret_cast<DWORD_PTR>(this));
}

void App::showList(std::vector<ListRow> rows,std::wstring empty) {
    auto& pane=listPane;
    if(!pane.window)return;
    if(pane.barDragging){pane.next=std::move(rows);pane.empty=std::move(empty);pane.waiting=true;return;}
    pane.waiting=false;
    if(pane.rows==rows&&pane.empty==empty)return;
    const bool same=!pane.rows.empty()&&sameListRows(pane.rows,rows);
    pane.empty=std::move(empty);
    if(!same){
        // The buttons of the rows that stay are kept, with the focus one of them may have.
        const bool focused=IsChild(pane.window,GetFocus())!=FALSE;
        auto old=std::exchange(pane.buttons,{});
        for(const auto& row:rows){
            HWND button{};
            if(!row.action.empty())for(size_t i=0;i<old.size();++i)
                if(old[i]&&pane.rows[i].key==row.key){button=std::exchange(old[i],nullptr);break;}
            if(!button&&!row.action.empty()){
                button=child(pane.window,L"BUTTON",L"",0,0,0,1,1,BS_OWNERDRAW|BS_NOTIFY|WS_TABSTOP,false);
                if(button)SetWindowSubclass(button,listPaneSkin,0,reinterpret_cast<DWORD_PTR>(this));
            }
            pane.buttons.push_back(button);
        }
        for(const auto button:old)if(button)DestroyWindow(button);
        HWND after=HWND_TOP; // Tab follows the rows.
        for(const auto button:pane.buttons)if(button){
            SetWindowPos(button,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
            after=button;
        }
        if(focused&&!IsChild(pane.window,GetFocus()))SetFocus(dropdown);
        pane.hover=-1;
    }
    pane.rows=std::move(rows);
    pane.places=listPlaces(pane.rows,{p(32),p(42),p(28)});
    pane.content=pane.places.empty()?0:pane.places.back().top+pane.places.back().height;
    for(size_t i=0;i<pane.rows.size();++i)if(pane.buttons[i]){
        const auto caption=pane.rows[i].name+L"、"+(pane.rows[i].detail.empty()?L"":pane.rows[i].detail+L"、")+pane.rows[i].action;
        if(windowText(pane.buttons[i])!=caption)SetWindowTextW(pane.buttons[i],caption.c_str());
    }
    layoutDropdown(); // Places the pane.
    layoutList();
    updateListHover();
    InvalidateRect(pane.window,nullptr,FALSE);
}

void App::layoutListPanel(int w,int h) {
    if(!listPane.window)return;
    SetWindowPos(listPane.window,nullptr,p(listSide),p(listTop),w-2*p(listSide),std::max(p(40),h-p(listTop+listBottom)),
        SWP_NOACTIVATE|SWP_NOZORDER);
    if(const auto link=GetDlgItem(dropdown,detail+19))
        SetWindowPos(link,nullptr,p(listSide),h-p(42),0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
    if(const auto again=GetDlgItem(dropdown,detail+listRefresh)){
        RECT size{};
        GetClientRect(again,&size);
        SetWindowPos(again,nullptr,w-p(listSide)-static_cast<int>(width(size)),h-p(42),0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
    }
}

RECT App::listRowArea(size_t row) const {
    RECT client{};
    GetClientRect(listPane.window,&client);
    const int top=listPane.places[row].top-listPane.scroll;
    return {0,top,client.right,top+listPane.places[row].height};
}

RECT App::listActionArea(size_t row) const {
    const auto area=listRowArea(row);
    const int wide=ui::textWidth(listPane.rows[row].action,font)+p(24),middle=(area.top+area.bottom)/2,right=area.right-p(barRoom+4);
    return {right-wide,middle-p(15),right,middle+p(15)};
}

void App::layoutList() {
    auto& pane=listPane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    const int view=static_cast<int>(height(client));
    pane.scroll=listScrollClamp(pane.scroll,pane.content,view);
    const auto place=[&](HWND control,const RECT& box,bool shown){
        SetWindowPos(control,nullptr,box.left,box.top,static_cast<int>(width(box)),static_cast<int>(height(box)),
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS|SWP_NOREDRAW|(shown?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    };
    // A row outside the list stays in the order of Tab, which scrolls to it.
    for(size_t i=0;i<pane.rows.size();++i)if(pane.buttons[i])place(pane.buttons[i],listActionArea(i),true);
    if(pane.bar)place(pane.bar,{client.right-p(barRoom),0,client.right,view},pane.content>view);
}

void App::scrollList(int to) {
    auto& pane=listPane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    to=listScrollClamp(to,pane.content,static_cast<int>(height(client)));
    if(to==pane.scroll)return;
    UpdateWindow(pane.window); // What waits to be drawn is still meant for the old place.
    const int moved=pane.scroll-to;
    pane.scroll=to;
    hideTip(trayTip);
    layoutList();
    // What stays in sight is moved and only the rest is drawn. The smooth edges were mixed for the colours a
    // little further up or down, so the list is drawn afresh once it rests.
    const RECT rows{0,0,client.right-p(barRoom),client.bottom},edge{client.right-p(barRoom),0,client.right,client.bottom};
    ScrollWindowEx(pane.window,0,moved,&rows,&rows,nullptr,nullptr,SW_INVALIDATE);
    InvalidateRect(pane.window,&edge,FALSE);
    SetTimer(pane.window,settleTimer,150,nullptr);
    updateListHover();
}

void App::pressList(HWND button) {
    const auto& pane=listPane;
    for(size_t i=0;i<pane.buttons.size();++i)if(pane.buttons[i]==button){
        const auto row=pane.rows[i]; // The page may show other rows at once.
        listAction(row);
        return;
    }
}

bool App::listKey(const MSG& msg) {
    auto& pane=listPane;
    if(!pane.window||msg.message!=WM_KEYDOWN||GetParent(msg.hwnd)!=pane.window)return false;
    const auto at=std::find(pane.buttons.begin(),pane.buttons.end(),msg.hwnd);
    if(at==pane.buttons.end())return false;
    const auto go=[&](int from,int step){
        for(int i=from;i>=0&&i<static_cast<int>(pane.buttons.size());i+=step)
            if(pane.buttons[i]){SetFocus(pane.buttons[i]);return;}
    };
    const int row=static_cast<int>(at-pane.buttons.begin()),last=static_cast<int>(pane.buttons.size())-1;
    switch(msg.wParam){
    case VK_UP:go(row-1,-1);break;
    case VK_DOWN:go(row+1,1);break;
    case VK_HOME:go(0,1);break;
    case VK_END:go(last,-1);break;
    // IsDialogMessage would send Enter to the default command of the panel.
    case VK_RETURN:if(!(msg.lParam&(1LL<<30)))pressList(msg.hwnd);return true;
    default:return false;
    }
    SendMessageW(dropdown,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    return true;
}

// The pointer may be over drawn pixels, a button or the backing window, so the row follows its position.
void App::updateListHover() {
    auto& pane=listPane;
    if(!pane.window)return;
    POINT at{};
    GetCursorPos(&at);
    const auto top=WindowFromPoint(at);
    int next=-1;
    if(top==pane.window||GetParent(top)==pane.window||dropdownSurface.isInputWindow(top)){
        RECT client{};
        GetClientRect(pane.window,&client);
        ScreenToClient(pane.window,&at);
        if(PtInRect(&client,at)&&at.x<client.right-p(barRoom))for(size_t i=0;i<pane.rows.size();++i){
            const auto area=listRowArea(i);
            if(pane.rows[i].kind==ListRow::Kind::item&&PtInRect(&area,at))next=static_cast<int>(i);
        }
    }
    if(next==pane.hover)return;
    const int previous=std::exchange(pane.hover,next);
    syncSurface(dropdown);
    for(const int row:{previous,next})if(row>=0&&row<static_cast<int>(pane.rows.size())){
        const auto area=listRowArea(static_cast<size_t>(row));
        InvalidateRect(pane.window,&area,FALSE);
    }
    hideTip(trayTip);
    KillTimer(pane.window,nameTimer);
    if(next>=0)SetTimer(pane.window,nameTimer,420,nullptr);
}

RECT App::listNameArea(size_t row) const {
    const auto& what=listPane.rows[row];
    auto area=listRowArea(row);
    area.left+=p(42); // Below the title, which stands after the way back.
    area.right=what.action.empty()?area.right-p(barRoom+8):listActionArea(row).left-p(6);
    if(!what.detail.empty())area.right-=ui::textWidth(what.detail,smallFont)+p(12);
    if(what.locked||what.checked)area.right-=p(20);
    return area;
}

// The whole name of a row that has no room for it.
void App::showListName() {
    const auto& pane=listPane;
    if(pane.hover<0||pane.hover>=static_cast<int>(pane.rows.size())||pane.barDragging)return;
    const auto row=static_cast<size_t>(pane.hover);
    auto area=listNameArea(row);
    if(ui::textWidth(pane.rows[row].name,font)<=width(area))return;
    MapWindowPoints(pane.window,nullptr,reinterpret_cast<POINT*>(&area),2);
    trayTip.lines[0]=pane.rows[row].name;trayTip.lines[1].clear();
    placeTip(trayTip,(area.left+area.right)/2,area.bottom-p(4),p(290));
}

std::vector<ui::Plate> App::listPlates() const {
    const auto& pane=listPane;
    std::vector<ui::Plate> plates;
    if(!pane.window||pane.hover<0||pane.hover>=static_cast<int>(pane.rows.size()))return plates;
    RECT client{},area=listRowArea(static_cast<size_t>(pane.hover));
    GetClientRect(pane.window,&client);
    area.right-=p(barRoom);
    InflateRect(&area,0,-p(1));
    if(!IntersectRect(&area,&area,&client))return plates;
    MapWindowPoints(pane.window,dropdown,reinterpret_cast<POINT*>(&area),2);
    auto plate=controlPlate({0,0,1,1},ui::rowRadius,ControlVeil::hover);
    plate.area=area;
    plates.push_back(plate);
    return plates;
}

// r starts at the origin and lies over the colours behind the row.
void App::drawListRow(HDC dc,RECT r,size_t at) const {
    const auto c=palette();
    const auto& row=listPane.rows[at];
    const UINT line=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
    const int middle=static_cast<int>(height(r))/2;
    if(row.kind==ListRow::Kind::heading){
        ui::label(dc,row.name,{p(ui::rowInset),r.top+p(6),r.right-p(barRoom),r.bottom},smallFont,c.quiet,line);
        return;
    }
    if(row.kind==ListRow::Kind::note){
        ui::label(dc,row.name,{p(row.below?42:ui::rowInset),r.top,r.right-p(barRoom),r.bottom},smallFont,c.quiet,line);
        return;
    }
    const auto tint=row.current?c.accent:c.quiet;
    if(row.bars>=0)ui::signal(dc,symbolAt(p(7),middle-p(10),p(20)),row.bars,tint,ui::mix(c.quiet,c.base,.65));
    else if(row.symbol){
        const wchar_t text[]{row.symbol,0};
        ui::label(dc,text,symbolAt(p(7),middle-p(10),p(20)),pluginIconFont,row.quiet?c.quiet:c.text,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
    }else ui::icon(dc,row.glyph,symbolAt(p(ui::rowInset),middle-p(9),p(18)),tint);
    const auto shift=[&](RECT box){OffsetRect(&box,0,-listRowArea(at).top);return box;};
    const auto name=shift(listNameArea(at));
    ui::label(dc,row.name,name,font,row.quiet?c.quiet:c.text,line);
    int x=std::min(static_cast<int>(name.right),static_cast<int>(name.left)+ui::textWidth(row.name,font))+p(6);
    if(row.locked)ui::icon(dc,Glyph::lock,symbolAt(x,middle-p(6),p(12)),c.quiet);
    else if(row.checked)ui::icon(dc,Glyph::check,symbolAt(x,middle-p(7),p(14)),c.accent);
    const auto action=row.action.empty()?RECT{r.right-p(barRoom+8),0,r.right-p(barRoom+8),0}:shift(listActionArea(at));
    // In use is told by a word or a check as well, not by the colour alone.
    const int end=action.left-p(6);
    ui::label(dc,row.detail,{name.right,r.top,end,r.bottom},smallFont,row.current?c.text:c.quiet,line|DT_RIGHT);
    if(row.action.empty())return;
    const auto button=listPane.buttons[at];
    POINT pointer{};
    GetCursorPos(&pointer);ScreenToClient(listPane.window,&pointer);
    const auto area=listActionArea(at);
    const bool hot=static_cast<int>(at)==listPane.hover&&PtInRect(&area,pointer);
    const bool focused=GetFocus()==button&&!(SendMessageW(button,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    if(hot||focused)ui::card(dc,action,p(ui::controlRadius),hot?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
    ui::label(dc,row.action,action,font,row.current&&!row.checked?c.quiet:row.away?c.text:c.accent,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
}

void App::paintList(HDC dc) {
    auto& pane=listPane;
    RECT client{};
    GetClientRect(pane.window,&client);
    const auto draw=[&](const RECT& area,const std::function<void(HDC,RECT)>& paint){
        RECT surface=area;
        if(!ui::LabelLog::current()&&!RectVisible(dc,&area))return; // Asks for the exact region: after scrolling it is an edge and the bar.
        MapWindowPoints(pane.window,dropdown,reinterpret_cast<POINT*>(&surface),2);
        paintOnDropdown(dc,area,surface,paint);
        ExcludeClipRect(dc,area.left,area.top,area.right,area.bottom);
    };
    const int saved=SaveDC(dc);
    const bool scrolls=pane.content>height(client);
    if(scrolls)draw({client.right-p(barRoom),0,client.right,client.bottom},[&](HDC out,RECT r){
        const auto thumb=listThumb(pane.scroll,pane.content,static_cast<int>(height(r)),p(28));
        const int wide=p(pane.barDragging?6:4);
        ui::card(out,{r.right-p(2)-wide,thumb.top,r.right-p(2),thumb.top+thumb.height},wide/2,
            ui::mix(palette().quiet,palette().base,pane.barDragging?0:.35));
    });
    for(size_t i=0;i<pane.rows.size();++i){
        auto area=listRowArea(i);
        if(area.bottom<=0||area.top>=client.bottom)continue;
        if(scrolls)area.right-=p(barRoom);
        draw(area,[&](HDC out,RECT r){
            r.right=client.right; // The columns are those of the whole row.
            drawListRow(out,r,i);
        });
    }
    if(pane.rows.empty())draw(client,[&](HDC out,RECT r){
        InflateRect(&r,-p(12),0);
        ui::label(out,pane.empty,r,font,palette().quiet,DT_VCENTER|DT_CENTER|DT_WORDBREAK);
    });
    ui::fill(dc,client,dropdownGlass?paintKey:palette().base);
    RestoreDC(dc,saved);
}

LRESULT CALLBACK App::listPaneProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    auto* pane=static_cast<ListPane*>(GetPropW(hwnd,listProp));
    if(!self||!pane)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(hwnd,&ps);
        self->paintList(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINTCLIENT:self->paintList(reinterpret_cast<HDC>(w));return 0;
    case WM_SIZE:self->layoutList();return 0;
    case WM_GETOBJECT:return self->answerAutomation(hwnd,w,l).value_or(0);
    case WM_DRAWITEM:return TRUE; // The row is drawn as a whole.
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&tracking);
        self->updateListHover();
        return 0;
    }
    case WM_MOUSELEAVE:self->updateListHover();return 0;
    case WM_MOUSEWHEEL:
        if(!pane->barDragging)self->scrollList(pane->scroll-MulDiv(GET_WHEEL_DELTA_WPARAM(w),self->p(63),WHEEL_DELTA));
        return 0;
    case WM_TIMER:
        KillTimer(hwnd,w);
        if(w==settleTimer)InvalidateRect(hwnd,nullptr,FALSE);
        else self->showListName();
        return 0;
    case WM_COMMAND:
        if(l&&buttonPressed(HIWORD(w)))self->pressList(reinterpret_cast<HWND>(l));
        return 0;
    case WM_NCDESTROY:
        for(const auto prop:{listProp,inputContainer,ui::surfaceWheelControl})RemovePropW(hwnd,prop);
        *pane={};
        self->hideTip(self->trayTip); // It may name a row of this list.
        break;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

// The buttons and the scroll bar: they take the input, and the pane draws what they stand for.
LRESULT CALLBACK App::listPaneSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& pane=app.listPane;
    const auto redraw=[&]{
        const auto at=std::find(pane.buttons.begin(),pane.buttons.end(),hwnd);
        if(at==pane.buttons.end())return;
        const auto area=app.listRowArea(static_cast<size_t>(at-pane.buttons.begin()));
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
        RemoveWindowSubclass(hwnd,listPaneSkin,key);
        return DefSubclassProc(hwnd,msg,w,l);
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        // The outline of the focus is for the keyboard.
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        app.hideTip(app.trayTip);
        break;
    case WM_MOUSEMOVE:case WM_MOUSELEAVE:
        if(msg==WM_MOUSEMOVE){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
        }
        if(GetCapture()!=hwnd){app.updateListHover();redraw();}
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
            app.scrollList(listScrollAtThumb(y-pane.barGrab,pane.content,view,least));
            InvalidateRect(pane.window,nullptr,FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if(pane.barDragging)app.scrollList(listScrollAtThumb(y-pane.barGrab,pane.content,view,least));
            return 0;
        case WM_LBUTTONUP:case WM_CANCELMODE:
            if(GetCapture()==hwnd)ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            pane.barDragging=false;
            InvalidateRect(pane.window,nullptr,FALSE);
            if(pane.waiting)app.showList(std::move(pane.next),std::wstring(pane.empty));
            return 0;
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(msg==WM_SETFOCUS){
        const auto at=std::find(pane.buttons.begin(),pane.buttons.end(),hwnd);
        if(at!=pane.buttons.end()){
            const auto& place=pane.places[static_cast<size_t>(at-pane.buttons.begin())];
            RECT client{};
            GetClientRect(pane.window,&client);
            app.scrollList(listScrollTo(pane.scroll,static_cast<int>(height(client)),place.top,place.height));
        }
    }
    if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_UPDATEUISTATE)redraw();
    return result;
}
} // namespace dx
