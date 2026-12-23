#include "app/app.h"
#include <oleacc.h>

namespace dx {
namespace {
constexpr wchar_t mixerClass[]=L"DesktopExtension.Mixer";
constexpr wchar_t mixerProp[]=L"DesktopExtension.MixerPane";
constexpr UINT_PTR nameTimer=1,settleTimer=2;
// DIPs. The list lies between the title and the link to the mixer of Windows.
constexpr int mixerWidth=430,listTop=52,listSide=12,listBottom=50,emptyHeight=88,barRoom=12;
constexpr int keyStep=2,pageStep=10;

struct Columns { RECT icon,name,slider,value,mute; };
}

// The parts of a row, which all rows share so that the sliders and numbers stand below each other.
template<class Scale> static Columns mixerColumns(Scale&& p,RECT row) {
    const int middle=(row.top+row.bottom)/2,right=row.right-p(barRoom);
    const auto box=[&](int left,int wide,int high){return RECT{left,middle-high/2,left+wide,middle-high/2+high};};
    Columns c{};
    c.icon=box(row.left+p(10),p(20),p(20));
    c.mute=box(right-p(34),p(32),p(32));
    c.value={c.mute.left-p(46),row.top,c.mute.left-p(6),row.bottom};
    c.name={c.icon.right+p(10),row.top,c.icon.right+p(128),row.bottom};
    // The line begins and ends half a knob inside the control.
    c.slider={c.name.right,middle-p(15),c.value.left-p(2),middle-p(15)+p(30)};
    return c;
}

int App::mixerListHeight() const {
    const int most=std::max(p(160),static_cast<int>(height(screen.rcWork))*7/10-p(listTop+listBottom));
    return std::min(mixerPane.content>0?mixerPane.content:p(emptyHeight),most);
}

SIZE App::mixerPanelSize() const {
    // layoutDropdown() scales this and takes the inset off.
    const int rows=MulDiv(mixerListHeight(),1000,std::max(1,p(1000)))+1;
    return {mixerWidth,listTop+rows+listBottom+26};
}

void App::mixerWidgets() {
    static bool ready=false;
    if(!ready){
        WNDCLASSW type{};
        type.hInstance=instance();type.lpszClassName=mixerClass;type.lpfnWndProc=mixerProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"Mixer class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        ready=true;
    }
    auto& pane=mixerPane;
    pane.hover=-1;pane.waiting=pane.barDragging=false;pane.wheel={};
    pane.window=CreateWindowExW(WS_EX_CONTROLPARENT,mixerClass,L"アプリ別の音量",WS_CHILD|WS_VISIBLE,
        p(listSide),p(listTop),p(mixerWidth-2*listSide),mixerListHeight(),dropdown,nullptr,instance(),this);
    if(!pane.window){log(L"Mixer could not be created");return;}
    SetPropW(pane.window,mixerProp,&pane);
    // The backing window behind the clear pixels looks for the control under the pointer in here.
    SetPropW(pane.window,inputContainer,reinterpret_cast<HANDLE>(1));
    SetPropW(pane.window,ui::surfaceWheelControl,reinterpret_cast<HANDLE>(1));
    panelChildren.push_back(pane.window);
    // Not a stop of Tab: the keyboard scrolls by moving through the rows.
    pane.bar=child(pane.window,TRACKBAR_CLASSW,L"スクロール",0,0,0,1,1,TBS_VERT|TBS_NOTICKS,false);
    if(pane.bar)SetWindowSubclass(pane.bar,mixerSkin,0,reinterpret_cast<DWORD_PTR>(this));
    if(!mixer.isOpen()){
        // The pictures are made on the worker of the mixer and only drawn here.
        mixer.open(bar,mixerReady,{{},[images=std::make_shared<DockImages>()](const std::wstring& target){
            auto image=std::make_shared<DockImages::Image>(images->load(target));
            return image->pixels?std::shared_ptr<const void>(std::move(image)):nullptr;
        }});
    }
    if(pane.shown)showMixer(pane.shown,true);
}

void App::closeMixer() {
    mixer.close();
    mixerPane.shown.reset();
    mixerPane.scroll=0;
}

bool App::mixerHeld() const {
    const auto capture=GetCapture();
    return capture&&mixerPane.window&&GetParent(capture)==mixerPane.window;
}

void App::mixerChanged() {
    if(!mixer.isOpen()||!mixerPane.window)return;
    showMixer(mixer.snapshot(),false);
}

void App::showMixer(std::shared_ptr<const AudioSnapshot> audio,bool rebuild) {
    auto& pane=mixerPane;
    if(!audio->ready)return;
    auto next=mixerRows(*audio,pane.collapsed,{p(36),p(40),p(32),p(10)});
    std::vector<MixerRow> now;
    for(const auto& item:pane.items)now.push_back(item.row);
    const bool same=!rebuild&&sameMixerRows(now,next.rows);
    // Rows that come or go would pull the slider away from under the hand that holds it.
    if(!same&&mixerHeld()){pane.waiting=true;return;}
    pane.waiting=false;
    pane.shown=std::move(audio);
    pane.content=next.height;
    if(!same)arrangeMixer(std::move(next.rows));
    else for(size_t i=0;i<pane.items.size();++i)pane.items[i].row=std::move(next.rows[i]);
    const auto names=mixerNames(*pane.shown);
    for(auto& item:pane.items)readMixerItem(item,names);
    if(!same){
        layoutDropdown(); // Places the pane, which places its controls.
        layoutMixer();
        updateMixerHover();
    }
    InvalidateRect(pane.window,nullptr,FALSE);
}

// Keeps the controls of the rows that stay, with the focus one of them may have.
void App::arrangeMixer(std::vector<MixerRow> rows) {
    auto& pane=mixerPane;
    pane.changing=true;
    auto before=std::exchange(pane.items,{});
    const bool focused=IsChild(pane.window,GetFocus())!=FALSE;
    for(auto& row:rows){
        const auto known=std::find_if(before.begin(),before.end(),[&](const MixerItem& item){return item.row.key==row.key;});
        if(known!=before.end()){
            known->row=std::move(row);
            pane.items.push_back(std::move(*known));
            before.erase(known);
            continue;
        }
        MixerItem item;
        item.row=std::move(row);
        const auto button=[&]{
            const auto made=child(pane.window,L"BUTTON",L"",0,0,0,1,1,BS_OWNERDRAW|BS_NOTIFY|WS_TABSTOP,false);
            if(made)SetWindowSubclass(made,mixerSkin,0,reinterpret_cast<DWORD_PTR>(this));
            return made;
        };
        if(item.row.kind==MixerRow::Kind::output)item.toggle=button();
        if(item.row.kind==MixerRow::Kind::master||item.row.kind==MixerRow::Kind::app){
            item.slider=child(pane.window,TRACKBAR_CLASSW,L"",0,0,0,1,1,TBS_NOTICKS|WS_TABSTOP,false);
            if(item.slider){
                SetWindowSubclass(item.slider,mixerSkin,0,reinterpret_cast<DWORD_PTR>(this));
                SendMessageW(item.slider,TBM_SETRANGE,FALSE,MAKELPARAM(0,100));
            }
            item.mute=button();
        }
        pane.items.push_back(std::move(item));
    }
    for(const auto& item:before)for(const auto control:{item.toggle,item.slider,item.mute})if(control)DestroyWindow(control);
    pane.hover=-1;
    // Tab follows the rows.
    HWND after=HWND_TOP;
    for(const auto& item:pane.items)for(const auto control:{item.toggle,item.slider,item.mute})if(control){
        SetWindowPos(control,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
        after=control;
    }
    if(focused&&!IsChild(pane.window,GetFocus()))SetFocus(dropdown);
    pane.changing=false;
}

void App::readMixerItem(MixerItem& item,const std::vector<std::wstring>& names) {
    const auto& audio=*mixerPane.shown;
    const auto& device=audio.devices[item.row.device];
    std::wstring name;
    const auto take=[&](const auto& source){
        item.adjustable=source.adjustable;
        if(item.sent>audio.applied||item.slider&&GetCapture()==item.slider)return;
        item.volume=mixerPercent(source.volume);
        item.muted=source.muted;
    };
    switch(item.row.kind){
    case MixerRow::Kind::output:name=device.name;break;
    case MixerRow::Kind::master:name=L"全体";take(device);break;
    case MixerRow::Kind::app:name=names[item.row.app];take(audio.apps[item.row.app]);break;
    case MixerRow::Kind::none:break;
    }
    const bool renamed=name!=item.name;
    item.name=std::move(name);
    const auto subject=item.row.kind==MixerRow::Kind::master?device.name:item.name;
    const auto caption=[](HWND control,const std::wstring& text){
        if(control&&windowText(control)!=text)SetWindowTextW(control,text.c_str());
    };
    caption(item.toggle,item.name+(device.isDefault?L"、既定の出力":L"")+
        (mixerPane.collapsed.contains(device.id)?L"、折りたたみ":L"、展開"));
    caption(item.mute,subject+(item.muted?L" の消音を解除":L" を消音"));
    if(item.slider){
        if(SendMessageW(item.slider,TBM_GETPOS,0,0)!=item.volume)SendMessageW(item.slider,TBM_SETPOS,FALSE,item.volume);
        if(!dropdownAccessibility)
            CoCreateInstance(CLSID_AccPropServices,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dropdownAccessibility));
        if(renamed&&dropdownAccessibility)dropdownAccessibility->SetHwndPropStr(item.slider,
            static_cast<DWORD>(OBJID_CLIENT),CHILDID_SELF,PROPID_ACC_NAME,(subject+L" の音量").c_str());
    }
    for(const auto control:{item.slider,item.mute})if(control)EnableWindow(control,item.adjustable);
}

// Places the list and the link below it in the panel.
void App::layoutMixerPanel(int w,int h) {
    if(!mixerPane.window)return;
    SetWindowPos(mixerPane.window,nullptr,p(listSide),p(listTop),w-2*p(listSide),std::max(p(40),h-p(listTop+listBottom)),
        SWP_NOACTIVATE|SWP_NOZORDER);
    if(const auto link=GetDlgItem(dropdown,detail+mixerLink))
        SetWindowPos(link,nullptr,p(listSide),h-p(42),0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
}

void App::layoutMixer(bool all) {
    const auto scale=[this](int v){return p(v);};
    auto& pane=mixerPane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    const int view=static_cast<int>(height(client));
    pane.scroll=mixerScrollClamp(pane.scroll,pane.content,view);
    constexpr UINT flags=SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS|SWP_NOREDRAW;
    const auto place=[&](HWND control,const RECT& box,bool shown){
        if(control)SetWindowPos(control,nullptr,box.left,box.top,static_cast<int>(width(box)),static_cast<int>(height(box)),
            flags|(shown?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    };
    for(auto& item:pane.items){
        const auto inView=[&](int top){return top<view&&top+item.row.height>0;};
        const int top=item.row.top-pane.scroll;
        // Moving a window takes time, and most rows of a long list are out of sight before and after.
        if(!all&&!inView(top)&&!inView(item.placed))continue;
        item.placed=top;
        const RECT row{0,item.row.top-pane.scroll,client.right,item.row.top-pane.scroll+item.row.height};
        const auto c=mixerColumns(scale,row);
        // A row outside the list stays in the order of Tab, which scrolls to it; it is not drawn.
        place(item.toggle,{row.left,row.top,row.right-p(barRoom),row.bottom},true);
        place(item.slider,c.slider,item.adjustable);
        place(item.mute,c.mute,item.adjustable);
    }
    place(pane.bar,{client.right-p(barRoom),0,client.right,view},pane.content>view);
}

void App::scrollMixer(int to) {
    auto& pane=mixerPane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    to=mixerScrollClamp(to,pane.content,static_cast<int>(height(client)));
    if(to==pane.scroll)return;
    UpdateWindow(pane.window); // What waits to be drawn is still meant for the old place.
    const int moved=pane.scroll-to;
    pane.scroll=to;
    hideTip(trayTip);
    layoutMixer(false);
    // What stays in sight is moved and only the rest is drawn. The smooth edges were mixed for the colours a
    // little further up or down, so the list is drawn afresh once it rests.
    const RECT rows{0,0,client.right-p(barRoom),client.bottom};
    ScrollWindowEx(pane.window,0,moved,&rows,&rows,nullptr,nullptr,SW_INVALIDATE);
    const RECT edge{rows.right,0,client.right,client.bottom};
    InvalidateRect(pane.window,&edge,FALSE);
    SetTimer(pane.window,settleTimer,150,nullptr);
    updateMixerHover();
}

RECT App::mixerRowArea(const MixerItem& item) const {
    RECT client{};
    GetClientRect(mixerPane.window,&client);
    return {0,item.row.top-mixerPane.scroll,client.right,item.row.top-mixerPane.scroll+item.row.height};
}

MixerItem* App::mixerItemOf(HWND control) {
    if(control)for(auto& item:mixerPane.items)
        if(item.toggle==control||item.slider==control||item.mute==control)return &item;
    return nullptr;
}

void App::redrawMixerRow(HWND control) {
    if(const auto* item=mixerItemOf(control)){
        const auto area=mixerRowArea(*item);
        InvalidateRect(mixerPane.window,&area,FALSE);
    }
}

void App::moveMixerSlider(MixerItem& item,int value) {
    value=std::clamp(value,0,100);
    if(!item.adjustable||value==item.volume)return;
    const auto& device=mixerPane.shown->devices[item.row.device];
    item.volume=value;
    item.sent=mixer.setVolume(device.id,
        item.row.kind==MixerRow::Kind::app?mixerPane.shown->apps[item.row.app].key():std::wstring{},value/100.f);
    if(SendMessageW(item.slider,TBM_GETPOS,0,0)!=value)SendMessageW(item.slider,TBM_SETPOS,FALSE,value);
    NotifyWinEvent(EVENT_OBJECT_VALUECHANGE,item.slider,OBJID_CLIENT,CHILDID_SELF);
    redrawMixerRow(item.slider);
}

void App::pressMixer(HWND control) {
    auto* item=mixerItemOf(control);
    if(!item)return;
    const auto audio=mixerPane.shown;
    const auto& device=audio->devices[item->row.device];
    if(control==item->toggle){
        if(!mixerPane.collapsed.erase(device.id))mixerPane.collapsed.insert(device.id);
        const bool waited=mixerPane.waiting; // Rows that came while the button was held are not in `audio`.
        showMixer(audio,false);
        if(waited)mixerChanged();
    }else if(control==item->mute&&item->adjustable){
        item->muted=!item->muted;
        item->sent=mixer.setMuted(device.id,
            item->row.kind==MixerRow::Kind::app?audio->apps[item->row.app].key():std::wstring{},item->muted);
        const auto subject=item->row.kind==MixerRow::Kind::master?device.name:item->name;
        SetWindowTextW(item->mute,(subject+(item->muted?L" の消音を解除":L" を消音")).c_str());
        redrawMixerRow(control);
    }
}

// Over a slider the wheel moves that volume, and elsewhere it scrolls the list.
void App::wheelMixer(int delta,POINT at) {
    const auto scale=[this](int v){return p(v);};
    auto& pane=mixerPane;
    if(!pane.window||!pane.shown||mixerHeld())return;
    ScreenToClient(pane.window,&at);
    std::wstring under;
    for(const auto& item:pane.items){
        const auto line=mixerColumns(scale,mixerRowArea(item)).slider;
        if(item.slider&&item.adjustable&&PtInRect(&line,at))under=item.row.key;
    }
    pane.wheel.turn(under,ticks());
    if(pane.wheel.slider.empty()){
        scrollMixer(pane.scroll-MulDiv(delta,p(60),WHEEL_DELTA));
        return;
    }
    const int step=controlSliderWheelStep(delta,pane.wheel.remainder);
    for(auto& item:pane.items)if(item.row.key==pane.wheel.slider)moveMixerSlider(item,item.volume+step);
}

bool App::mixerKey(const MSG& msg) {
    if(!mixerPane.window||msg.message!=WM_KEYDOWN||GetParent(msg.hwnd)!=mixerPane.window)return false;
    auto* item=mixerItemOf(msg.hwnd);
    if(!item)return false;
    if(msg.hwnd!=item->slider){
        // IsDialogMessage would send Enter to the default command of the panel.
        if(msg.wParam!=VK_RETURN)return false;
        if(!(msg.lParam&(1LL<<30)))pressMixer(msg.hwnd);
        return true;
    }
    const auto toRow=[&](int step){
        for(int i=static_cast<int>(item-mixerPane.items.data())+step;i>=0&&i<static_cast<int>(mixerPane.items.size());i+=step)
            if(const auto& other=mixerPane.items[i];other.slider&&other.adjustable){SetFocus(other.slider);return;}
    };
    SendMessageW(dropdown,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    switch(msg.wParam){
    case VK_UP:toRow(-1);return true;
    case VK_DOWN:toRow(1);return true;
    case VK_LEFT:moveMixerSlider(*item,item->volume-keyStep);return true;
    case VK_RIGHT:moveMixerSlider(*item,item->volume+keyStep);return true;
    case VK_NEXT:moveMixerSlider(*item,item->volume-pageStep);return true;
    case VK_PRIOR:moveMixerSlider(*item,item->volume+pageStep);return true;
    case VK_HOME:moveMixerSlider(*item,0);return true;
    case VK_END:moveMixerSlider(*item,100);return true;
    case VK_SPACE:pressMixer(item->mute);return true;
    case VK_RETURN:return true;
    }
    return false;
}

// The pointer may be over drawn pixels, a control or the backing window, so the row follows its position.
void App::updateMixerHover() {
    auto& pane=mixerPane;
    if(!pane.window)return;
    POINT at{};
    GetCursorPos(&at);
    const auto top=WindowFromPoint(at);
    int next=-1;
    if(top==pane.window||GetParent(top)==pane.window||dropdownSurface.isInputWindow(top)){
        RECT client{};
        GetClientRect(pane.window,&client);
        ScreenToClient(pane.window,&at);
        if(PtInRect(&client,at)&&at.x<client.right-p(barRoom))for(size_t i=0;i<pane.items.size();++i){
            const auto area=mixerRowArea(pane.items[i]);
            if(pane.items[i].row.kind!=MixerRow::Kind::none&&PtInRect(&area,at))next=static_cast<int>(i);
        }
    }
    if(next==pane.hover)return;
    const int previous=std::exchange(pane.hover,next);
    syncSurface(dropdown);
    for(const int row:{previous,next})if(row>=0&&row<static_cast<int>(pane.items.size())){
        const auto area=mixerRowArea(pane.items[row]);
        InvalidateRect(pane.window,&area,FALSE);
    }
    hideTip(trayTip);
    KillTimer(pane.window,nameTimer);
    if(next>=0)SetTimer(pane.window,nameTimer,420,nullptr);
}

RECT App::mixerNameArea(const MixerItem& item) const {
    const auto scale=[this](int v){return p(v);};
    const auto row=mixerRowArea(item);
    const auto c=mixerColumns(scale,row);
    if(item.row.kind!=MixerRow::Kind::output)return c.name;
    return {row.left+p(56),row.top,row.right-p(barRoom+8)-ui::textWidth(mixerOutputNote(item),smallFont)-p(10),row.bottom};
}

// The whole name of a row that has no room for it.
void App::showMixerName() {
    const auto& pane=mixerPane;
    if(pane.hover<0||pane.hover>=static_cast<int>(pane.items.size())||mixerHeld())return;
    const auto& item=pane.items[pane.hover];
    RECT area=mixerNameArea(item);
    const auto face=item.row.kind==MixerRow::Kind::output?bold:font;
    if(ui::textWidth(item.name,face)<=width(area))return;
    MapWindowPoints(pane.window,nullptr,reinterpret_cast<POINT*>(&area),2);
    trayTip.lines[0]=item.name;trayTip.lines[1].clear();
    placeTip(trayTip,(area.left+area.right)/2,area.bottom-p(4),p(290));
}

std::wstring App::mixerOutputNote(const MixerItem& item) const {
    const auto& device=mixerPane.shown->devices[item.row.device];
    std::wstring note;
    if(mixerPane.collapsed.contains(device.id))
        note=std::to_wstring(mixerAppCount(*mixerPane.shown,device.id))+L" 個のアプリ";
    if(device.isDefault)note+=note.empty()?L"既定の出力":L" ・ 既定の出力";
    return note;
}

std::vector<ui::Plate> App::mixerPlates() const {
    const auto& pane=mixerPane;
    std::vector<ui::Plate> plates;
    if(!pane.window||pane.hover<0||pane.hover>=static_cast<int>(pane.items.size()))return plates;
    RECT client{},area=mixerRowArea(pane.items[pane.hover]);
    GetClientRect(pane.window,&client);
    area.right-=p(barRoom);
    InflateRect(&area,0,-p(1));
    if(!IntersectRect(&area,&area,&client))return plates;
    MapWindowPoints(pane.window,dropdown,reinterpret_cast<POINT*>(&area),2);
    auto plate=controlPlate({0,0,1,1},10,ControlVeil::hover);
    plate.area=area;
    plates.push_back(plate);
    return plates;
}

// r starts at the origin and lies over the colours behind the row.
void App::drawMixerRow(HDC dc,RECT r,const MixerItem& item,bool hover) const {
    const auto scale=[this](int v){return p(v);};
    const auto c=palette();
    const auto& audio=*mixerPane.shown;
    const auto& device=audio.devices[item.row.device];
    const auto parts=mixerColumns(scale,r);
    const UINT line=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
    const auto focused=[&](HWND control){
        return control&&GetFocus()==control&&!(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    };
    if(item.row.kind==MixerRow::Kind::none){
        ui::label(dc,L"音を出しているアプリはありません",{parts.name.left,r.top,r.right,r.bottom},smallFont,c.quiet,line);
        return;
    }
    if(item.row.kind==MixerRow::Kind::output){
        const int middle=height(r)/2;
        ui::icon(dc,mixerPane.collapsed.contains(device.id)?Glyph::chevron:Glyph::chevronDown,
            symbolAt(p(12),middle-p(6),p(12)),c.quiet);
        ui::icon(dc,device.kind==AudioDeviceKind::display?Glyph::monitor:
            device.kind==AudioDeviceKind::headphones||device.kind==AudioDeviceKind::headset?Glyph::headphones:Glyph::sound,
            symbolAt(p(31),middle-p(9),p(18)),device.isDefault?c.accent:c.quiet);
        const auto note=mixerOutputNote(item);
        const auto name=mixerNameArea(item);
        ui::label(dc,item.name,{name.left,r.top,name.right,r.bottom},bold,c.text,line);
        ui::label(dc,note,{name.right,r.top,r.right-p(barRoom+8),r.bottom},smallFont,c.quiet,line|DT_RIGHT);
        if(focused(item.toggle))ui::card(dc,{0,p(1),r.right-p(barRoom),r.bottom-p(1)},p(10),CLR_INVALID,c.focus);
        return;
    }
    const bool silent=item.muted||!item.adjustable;
    if(item.row.kind==MixerRow::Kind::app){
        const auto& app=audio.apps[item.row.app];
        const auto* image=static_cast<const DockImages::Image*>(app.icon.get());
        if(!image||!DockImages::draw(dc,parts.icon,*image))
            ui::icon(dc,app.system?Glyph::bell:Glyph::apps,symbolAt(parts.icon.left+p(1),parts.icon.top+p(1),p(18)),c.quiet);
    }
    ui::label(dc,item.name,parts.name,font,silent?c.quiet:c.text,line);
    if(!item.adjustable){
        ui::label(dc,L"このアプリの音量は変更できません",{parts.slider.left+p(10),r.top,parts.mute.right,r.bottom},smallFont,c.quiet,line);
        return;
    }
    const bool held=GetCapture()==item.slider;
    const RECT control{0,0,width(parts.slider),height(parts.slider)};
    RECT track=sliderTrack(control,p(10),p(held?6:hover?5:3));
    OffsetRect(&track,parts.slider.left,parts.slider.top);
    const int radius=std::max(1,static_cast<int>(height(track))/2),knob=p(held?7:hover?6:5);
    const int x=track.left+MulDiv(width(track),item.volume,100),middle=(track.top+track.bottom)/2;
    const auto tone=item.muted?c.quiet:c.accent;
    ui::card(dc,track,radius,c.track);
    if(item.volume)ui::card(dc,{track.left,track.top,x+1,track.bottom},radius,tone);
    ui::card(dc,{x-knob,middle-knob,x+knob+1,middle+knob+1},knob,item.muted?c.quiet:c.text);
    if(focused(item.slider))
        ui::card(dc,{parts.slider.left+1,parts.slider.top+1,parts.slider.right-1,parts.slider.bottom-1},p(8),CLR_INVALID,c.focus);
    // Muted is told by a word and another symbol, not by the colour alone.
    ui::label(dc,item.muted?L"消音":std::to_wstring(item.volume)+L"%",parts.value,font,silent?c.quiet:c.text,
        DT_SINGLELINE|DT_VCENTER|DT_RIGHT|DT_NOCLIP);
    ui::icon(dc,item.muted?Glyph::muted:Glyph::sound,symbolAt(parts.mute.left+p(7),parts.mute.top+p(7),p(18)),
        item.muted?c.text:c.quiet);
    if(focused(item.mute))ui::card(dc,parts.mute,p(10),CLR_INVALID,c.focus);
}

void App::paintMixer(HDC dc) {
    auto& pane=mixerPane;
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
    if(pane.content>height(client)){
        draw({client.right-p(barRoom),0,client.right,client.bottom},[&](HDC out,RECT r){
            const auto thumb=mixerThumb(pane.scroll,pane.content,static_cast<int>(height(r)),p(28));
            const int wide=p(pane.barDragging?6:4);
            ui::card(out,{r.right-p(2)-wide,thumb.top,r.right-p(2),thumb.top+thumb.height},wide/2,
                ui::mix(palette().quiet,palette().base,pane.barDragging?0:.35));
        });
    }
    if(pane.shown)for(size_t i=0;i<pane.items.size();++i){
        auto area=mixerRowArea(pane.items[i]);
        if(area.bottom<=0||area.top>=client.bottom)continue;
        if(pane.content>height(client))area.right-=p(barRoom);
        draw(area,[&](HDC out,RECT r){
            r.right=client.right; // The columns are those of the whole row.
            drawMixerRow(out,r,pane.items[i],static_cast<int>(i)==pane.hover);
        });
    }
    if(pane.items.empty())draw(client,[&](HDC out,RECT r){
        const auto audio=pane.shown;
        const wchar_t* text=!audio?L"音声出力を読み込んでいます":FAILED(audio->status)?L"音声の情報を取得できませんでした":
            L"使える音声出力がありません";
        ui::label(out,text,r,font,palette().quiet,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
    });
    ui::fill(dc,client,dropdownGlass?paintKey:palette().base);
    RestoreDC(dc,saved);
}

LRESULT CALLBACK App::mixerProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    auto* pane=static_cast<MixerPane*>(GetPropW(hwnd,mixerProp));
    if(!self||!pane)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(hwnd,&ps);
        self->paintMixer(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        self->paintMixer(reinterpret_cast<HDC>(w));
        return 0;
    case WM_SIZE:self->layoutMixer();return 0;
    case WM_GETOBJECT:return self->answerAutomation(hwnd,w,l).value_or(0);
    case WM_DRAWITEM:return TRUE; // The row is drawn as a whole.
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&tracking);
        self->updateMixerHover();
        return 0;
    }
    case WM_MOUSELEAVE:self->updateMixerHover();return 0;
    case WM_MOUSEWHEEL:self->wheelMixer(GET_WHEEL_DELTA_WPARAM(w),{GET_X_LPARAM(l),GET_Y_LPARAM(l)});return 0;
    case WM_TIMER:
        KillTimer(hwnd,w);
        if(w==settleTimer)InvalidateRect(hwnd,nullptr,FALSE);
        else self->showMixerName();
        return 0;
    case WM_COMMAND:
        if(l&&buttonPressed(HIWORD(w)))self->pressMixer(reinterpret_cast<HWND>(l));
        return 0;
    case WM_HSCROLL:
        if(auto* item=self->mixerItemOf(reinterpret_cast<HWND>(l))){
            self->moveMixerSlider(*item,static_cast<int>(SendMessageW(item->slider,TBM_GETPOS,0,0)));
            if(LOWORD(w)==TB_ENDTRACK){
                self->redrawMixerRow(item->slider);
                if(pane->waiting)self->mixerChanged();
                self->updateMixerHover();
            }
        }
        return 0;
    case WM_NCDESTROY:
        for(const auto prop:{mixerProp,inputContainer,ui::surfaceWheelControl})RemovePropW(hwnd,prop);
        pane->window=pane->bar=nullptr;
        pane->items.clear();
        pane->hover=-1;
        self->hideTip(self->trayTip); // It may name a row of this pane.
        break;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

// Every control of the pane: it takes the input, and the pane draws what it stands for.
LRESULT CALLBACK App::mixerSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& pane=app.mixerPane;
    const bool scrollBar=hwnd==pane.bar;
    switch(msg){
    case WM_GETOBJECT:
        if(const auto answer=app.answerAutomation(hwnd,w,l))return *answer;
        break;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:ValidateRect(hwnd,nullptr);return 0;
    case WM_PRINT:case WM_PRINTCLIENT:return 0;
    case WM_MOUSEWHEEL:return SendMessageW(GetParent(hwnd),msg,w,l);
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        // The outline of the focus is for the keyboard.
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        app.hideTip(app.trayTip);
        break;
    case WM_NCDESTROY:
        if(app.sliderDrag.window==hwnd)app.sliderDrag={};
        RemoveWindowSubclass(hwnd,mixerSkin,key);
        return DefSubclassProc(hwnd,msg,w,l);
    case WM_DESTROY:
        if(app.dropdownAccessibility)app.dropdownAccessibility->ClearHwndProps(hwnd,
            static_cast<DWORD>(OBJID_CLIENT),CHILDID_SELF,&PROPID_ACC_NAME,1);
        break;
    case WM_MOUSEMOVE:case WM_MOUSELEAVE:
        if(msg==WM_MOUSEMOVE){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
        }
        if(GetCapture()!=hwnd)app.updateMixerHover();
        break;
    }
    if(scrollBar){
        RECT area{};
        GetClientRect(hwnd,&area);
        const int view=static_cast<int>(height(area)),least=app.p(28),y=GET_Y_LPARAM(l);
        switch(msg){
        case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
            const auto thumb=mixerThumb(pane.scroll,pane.content,view,least);
            if(!thumb.height)return 0;
            // A press beside the thumb brings it there, and the drag goes on from that place.
            pane.barGrab=y>=thumb.top&&y<thumb.top+thumb.height?y-thumb.top:thumb.height/2;
            pane.barDragging=true;
            SetCapture(hwnd);
            app.scrollMixer(mixerScrollAtThumb(y-pane.barGrab,pane.content,view,least));
            InvalidateRect(pane.window,nullptr,FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if(pane.barDragging)app.scrollMixer(mixerScrollAtThumb(y-pane.barGrab,pane.content,view,least));
            return 0;
        case WM_LBUTTONUP:case WM_CANCELMODE:
            if(GetCapture()==hwnd)ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            pane.barDragging=false;
            InvalidateRect(pane.window,nullptr,FALSE);
            if(pane.waiting)app.mixerChanged();
            return 0;
        case WM_SETFOCUS:return 0;
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
    if(const auto* item=app.mixerItemOf(hwnd);item&&item->slider==hwnd&&app.sliderDragInput(hwnd,msg,l)){
        app.redrawMixerRow(hwnd);
        return 0;
    }
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_UPDATEUISTATE)app.redrawMixerRow(hwnd);
    // The focus moved by the keyboard has to be seen; a pressed control already is.
    if(msg==WM_SETFOCUS&&!pane.changing&&!(GetKeyState(VK_LBUTTON)&0x8000))if(const auto* item=app.mixerItemOf(hwnd)){
        RECT client{};
        GetClientRect(pane.window,&client);
        app.scrollMixer(mixerScrollTo(pane.scroll,static_cast<int>(height(client)),item->row.top,item->row.height));
    }
    return result;
}
} // namespace dx
