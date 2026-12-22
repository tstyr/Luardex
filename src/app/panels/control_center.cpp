// Compact controls over the dropdown's material layer.
#include "app/app.h"
#include "graphics/control_input.h"
#include "services/audio_endpoint.h"
#include <oleacc.h>
#include <windowsx.h>

namespace dx {
namespace {
bool connected(const std::wstring& state) { return state==L"接続済み"||state==L"オン"; }
}

SIZE controlTileSize(ControlTile::Kind kind) {
    using Kind=ControlTile::Kind;
    const auto rows=controlCenterLayout(controlCenterPreferredWidth,false,false);
    const auto& box=kind==Kind::connection?rows.network:kind==Kind::action?rows.actions[0]:
        kind==Kind::settings||kind==Kind::back?rows.settings:rows.mute;
    return {box.w,box.h};
}

int App::controlCenterWidth() const {
    const int available=MulDiv(std::max(0,width(screen.rcWork)-p(10)*2),96,dpi);
    return std::min(controlCenterPreferredWidth,available);
}

SIZE App::controlCenterSize() const {
    const int w=controlCenterWidth();
    return {w,controlCenterLayout(w,GetDlgItem(dropdown,detail+33)!=nullptr,!radio.battery.empty()).height};
}

// Child creation order is the keyboard order, so it follows the panel from the top.
void App::controlCenterWidgets() {
    const auto rows=controlCenterLayout(controlCenterWidth(),radio.brightness>=0,!radio.battery.empty());
    const auto add=[&](const wchar_t* name,int id,const ControlBox& box){
        const auto handle=button(dropdown,name,detail+id,box.x,box.y,box.w,box.h);
        panelChildren.push_back(handle);
        return handle;
    };
    float volume{};
    bool mute{};
    const bool audioAvailable=SUCCEEDED(defaultVolume(volume,mute));
    volumeMuted=audioAvailable&&mute;
    static bool reportedAccessibilityFailure{};
    if(!dropdownAccessibility&&FAILED(CoCreateInstance(CLSID_AccPropServices,nullptr,CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&dropdownAccessibility)))&&!std::exchange(reportedAccessibilityFailure,true))
        log(L"Control slider accessibility unavailable");
    const auto level=[&](const wchar_t* name,int id,const ControlBox& box,int value){
        const auto handle=child(dropdown,TRACKBAR_CLASSW,name,detail+id,box.x,box.y,box.w,box.h,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(handle,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
        SetPropW(handle,ui::surfaceWheelControl,reinterpret_cast<HANDLE>(1));
        if(handle&&dropdownAccessibility&&FAILED(dropdownAccessibility->SetHwndPropStr(handle,
            static_cast<DWORD>(OBJID_CLIENT),CHILDID_SELF,PROPID_ACC_NAME,name))&&
            !std::exchange(reportedAccessibilityFailure,true))log(L"Control slider accessibility name unavailable");
        SendMessageW(handle,TBM_SETRANGE,FALSE,MAKELPARAM(0,100));
        SendMessageW(handle,TBM_SETPOS,TRUE,value);
        panelChildren.push_back(handle);
        return handle;
    };
    add(radio.networkName(),10,rows.network);
    add(L"Bluetooth",11,rows.bluetooth);
    add(L"設定",13,rows.settings);
    for(size_t i=0;i+1<controlActions.size();++i)add(controlActions[i].name,controlActions[i].id,rows.actions[i]);
    EnableWindow(add(mute?L"消音解除":L"ミュート",8,rows.mute),audioAvailable);
    slider=level(L"システム音量",31,rows.volume,static_cast<int>(std::lround(volume*100)));
    EnableWindow(slider,audioAvailable);
    add(controlActions.back().name,controlActions.back().id,rows.actions.back());
    if(radio.brightness>=0)level(L"ディスプレイの明るさ",33,rows.brightness,radio.brightness);
}

// Veils of white on dark and of the text colour on light; system colours under high contrast.
ui::Plate App::controlPlate(const ControlBox& box,int radius,ControlVeil veil) const {
    const auto c=palette();
    const bool light=lightTheme();
    const RECT area{p(box.x),p(box.y),p(box.x)+p(box.w),p(box.y)+p(box.h)};
    if(highContrast())return {area,p(radius),veil==ControlVeil::hover?c.hover:c.card,255};
    const int alpha=light?13:18;
    return {area,p(radius),light?c.text:RGB(255,255,255),static_cast<BYTE>(alpha)};
}

void App::addControlPlates(std::vector<ui::Plate>& plates,const ControlBox& box,ControlTile::Kind kind,bool hover) const {
    if(kind==ControlTile::Kind::connection)plates.push_back(controlPlate(box,8,ControlVeil::group));
    if(hover)plates.push_back(controlPlate(box,8,ControlVeil::hover));
}

std::vector<ui::Plate> App::controlCenterPlates() const {
    using Kind=ControlTile::Kind;
    const auto rows=controlCenterLayout(controlCenterWidth(),GetDlgItem(dropdown,detail+33)!=nullptr,!radio.battery.empty());
    std::vector<ui::Plate> plates;
    plates.reserve(16);
    const auto add=[&](const ControlBox& box,Kind kind,int id){
        addControlPlates(plates,box,kind,dropdownHover&&GetDlgCtrlID(dropdownHover)==detail+id);
    };
    add(rows.settings,Kind::settings,13);
    add(rows.network,Kind::connection,10);
    add(rows.bluetooth,Kind::connection,11);
    for(size_t i=0;i+1<controlActions.size();++i)add(rows.actions[i],Kind::action,controlActions[i].id);
    add(rows.mute,Kind::mute,8);
    add(rows.actions.back(),Kind::settings,controlActions.back().id);
    return plates;
}

// Draws over the plates on the base colour, without the material layer.
void App::paintOnPlates(HDC target,const RECT& targetArea,const RECT& surfaceArea,std::span<const ui::Plate> plates,
    const std::function<void(HDC,RECT)>& paint) const {
    const int w=width(surfaceArea),h=height(surfaceArea);
    if(w<=0||h<=0)return;
    std::vector<DWORD> under(static_cast<size_t>(w)*h);
    const auto base=palette().base;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const auto color=ui::underPlates(base,plates,surfaceArea.left+x,surfaceArea.top+y);
        under[static_cast<size_t>(y)*w+x]=
            (static_cast<DWORD>(GetRValue(color))<<16)|(GetGValue(color)<<8)|GetBValue(color);
    }
    ui::paintOverUnderlay(target,targetArea,under,paintKey,false,paint);
}

// Draws over the colours behind surfaceArea (dropdown coordinates) and writes to targetArea of target.
void App::paintOnDropdown(HDC target,const RECT& targetArea,const RECT& surfaceArea,
    const std::function<void(HDC,RECT)>& paint) {
    const int w=width(surfaceArea),h=height(surfaceArea);
    if(w<=0||h<=0)return;
    if(dropdownGlass){
        std::vector<DWORD> under(static_cast<size_t>(w)*h);
        if(dropdownSurface.underlay(surfaceArea,under)){
            ui::paintOverUnderlay(target,targetArea,under,paintKey,true,paint);
            return;
        }
    }
    paintOnPlates(target,targetArea,surfaceArea,controlCenterPlates(),paint);
}

void App::drawControlCenter(HDC dc,RECT area) {
    const auto c=palette();
    const auto rows=controlCenterLayout(controlCenterWidth(),GetDlgItem(dropdown,detail+33)!=nullptr,!radio.battery.empty());
    // Without the material layer the plates are painted here, under the children.
    if(!dropdownGlass)paintOnDropdown(dc,area,area,[](HDC,RECT){});
    const auto write=[&](const ControlBox& box,const std::function<void(HDC,RECT)>& paint){
        const RECT at{p(box.x),p(box.y),p(box.x)+p(box.w),p(box.y)+p(box.h)};
        paintOnDropdown(dc,at,at,paint);
    };
    if(!radio.battery.empty())write(rows.battery,[&](HDC out,RECT r){
        ui::icon(out,Glyph::battery,symbolAt(0,(height(r)-p(16))/2,p(16)),c.quiet);
        surfaceText(out,radio.battery,{p(24),0,r.right,r.bottom},smallFont,c.quiet);
    });
}

bool App::drawControlCenterButton(const DRAWITEMSTRUCT& item) {
    if(panel!=Panel::control||GetParent(item.hwndItem)!=dropdown)return false;
    using Kind=ControlTile::Kind;
    const int choice=static_cast<int>(item.CtlID)-detail;
    ControlTile tile;
    if(!controlOverview()){
        if(choice==19||choice==27){
            const auto c=palette();
            const bool pressed=(item.itemState&ODS_SELECTED)!=0;
            const bool focus=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
                !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
            ui::fill(item.hDC,item.rcItem,dropdownGlass?paintKey:c.base);
            if(pressed||GetPropW(item.hwndItem,buttonHover)||focus)ui::card(item.hDC,item.rcItem,p(8),
                pressed?ui::mix(c.hover,c.text,.10):c.hover,focus?c.focus:CLR_INVALID);
            auto label=item.rcItem;
            InflateRect(&label,-p(8),0);
            surfaceText(item.hDC,windowText(item.hwndItem),label,smallFont,c.text);
            return true;
        }
        if(choice!=25)return false;
        tile={Kind::back,Glyph::back};
    }else if(choice==10||choice==11){
        const bool network=choice==10;
        tile={Kind::connection,network?networkGlyph(radio):Glyph::bluetooth,windowText(item.hwndItem),
            network?radio.networkStatus():radio.bluetooth};
        tile.active=connected(tile.status);
    }else if(choice==8)tile={Kind::mute,Glyph::sound,{},{},volumeMuted};
    else if(choice==13)tile={Kind::settings,Glyph::settings};
    else if(choice==controlActions.back().id)tile={Kind::settings,controlActions.back().glyph};
    else{
        const auto action=std::find_if(controlActions.begin(),controlActions.end(),
            [&](const ControlAction& a){return a.id==choice;});
        if(action==controlActions.end())return false;
        tile={Kind::action,action->glyph,action->caption};
    }
    tile.pressed=(item.itemState&ODS_SELECTED)!=0;
    tile.disabled=(item.itemState&ODS_DISABLED)!=0;
    tile.focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
        !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    RECT client{};
    GetClientRect(item.hwndItem,&client);
    RECT surface=client;
    MapWindowPoints(item.hwndItem,dropdown,reinterpret_cast<POINT*>(&surface),2);
    if(!controlOverview()){
        ui::fill(item.hDC,client,dropdownGlass?paintKey:palette().base);
        tile.hovered=GetPropW(item.hwndItem,buttonHover)!=nullptr;
        drawControlTile(item.hDC,client,tile);
    }else paintOnDropdown(item.hDC,client,surface,[&](HDC dc,RECT r){drawControlTile(dc,r,tile);});
    return true;
}

// Draws over the tile's plates. r starts at the origin.
void App::drawControlTile(HDC dc,RECT r,const ControlTile& tile) const {
    const auto c=palette();
    const auto ink=tile.disabled?c.quiet:c.text;
    const int h=height(r),size=p(16),radius=p(8);
    if(tile.pressed||tile.hovered)
        ui::card(dc,r,radius,tile.pressed?ui::mix(c.hover,c.text,.10):c.hover);
    switch(tile.kind){
    case ControlTile::Kind::connection:{
        ui::icon(dc,tile.glyph,symbolAt(p(8),(h-size)/2,size),tile.active?c.accent:ink);
        const int left=p(30),right=std::max(left,static_cast<int>(r.right)-p(18));
        surfaceText(dc,tile.caption,{left,p(4),right,p(23)},font,ink);
        surfaceText(dc,tile.status,{left,p(22),right,p(40)},smallFont,c.quiet);
        ui::icon(dc,Glyph::chevron,symbolAt(r.right-p(15),(h-p(11))/2,p(11)),c.quiet);
        break;
    }
    case ControlTile::Kind::action:{
        ui::icon(dc,tile.glyph,symbolAt((width(r)-size)/2,p(2),size),ink);
        ui::label(dc,tile.caption,{p(2),p(18),r.right-p(2),r.bottom},smallFont,ink,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        break;
    }
    case ControlTile::Kind::back:case ControlTile::Kind::settings:case ControlTile::Kind::mute:{
        const int left=(width(r)-size)/2,top=(h-size)/2;
        ui::icon(dc,tile.glyph,symbolAt(left,top,size),tile.active?c.accent:ink);
        if(tile.active)ui::icon(dc,Glyph::close,symbolAt(left+p(12),top+p(9),p(9)),ink);
        break;
    }
    }
    if(highContrast()||tile.focused)ui::card(dc,r,radius,CLR_INVALID,tile.focused?c.focus:c.line);
}

void App::paintControlSlider(HWND control,HDC target) {
    RECT client{};
    GetClientRect(control,&client);
    RECT surface=client;
    MapWindowPoints(control,dropdown,reinterpret_cast<POINT*>(&surface),2);
    const bool volume=GetDlgCtrlID(control)==detail+31;
    const auto level=controlLevelOf(control,volume,volume&&volumeMuted);
    paintOnDropdown(target,client,surface,[&](HDC dc,RECT r){drawControlLevel(dc,r,level);});
}

// What a trackbar shows as a level.
ControlLevel App::controlLevelOf(HWND control,bool volume,bool muted) {
    return {volume,std::clamp(static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0)),0,100),muted,
        GetFocus()==control&&!(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS),!IsWindowEnabled(control)};
}

// Draws over the level's track plate. r starts at the origin.
void App::drawControlLevel(HDC dc,RECT r,const ControlLevel& level) const {
    const auto c=palette();
    const int h=height(r),mid=h/2;
    const auto [left,right]=controlLevelTrack(r,p(level.volume?7:27),p(50));
    const int x=sliderKnobX(left,right,0,100,level.value);
    const int size=p(16);
    if(!level.volume)ui::icon(dc,Glyph::brightness,symbolAt(p(6),(h-size)/2,size),c.quiet);
    const int half=std::max(1,p(2));
    const int start=left;
    ui::card(dc,{start,mid-half,right,mid+half},half,c.track);
    if(!level.disabled){
        const auto ink=level.muted?c.quiet:c.accent;
        if(x>start)ui::card(dc,{start,mid-half,x,mid+half},half,ink);
        const int thumb=p(4);
        ui::card(dc,{x-thumb,mid-thumb,x+thumb,mid+thumb},thumb,ink);
    }
    const RECT amount{right+p(5),0,r.right-p(3),h};
    const std::wstring text=level.disabled?L"—":std::to_wstring(level.value)+L"%";
    ui::label(dc,text,amount,mono,c.text,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
    if(level.focused)ui::card(dc,r,p(8),CLR_INVALID,c.focus);
}

// A press moves the value to the pointer and dragging follows it. Volume changes while it moves;
// brightness, a slow DDC/CI request, on release. Keys stay with the trackbar.
bool App::controlSliderInput(HWND control,UINT msg,WPARAM w,LPARAM l) {
    const bool volume=GetDlgCtrlID(control)==detail+31;
    auto& remainder=controlWheelRemainder[volume?0:1];
    const auto position=[&]{return static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));};
    const auto move=[&](int value){
        value=std::clamp(value,0,100);
        if(value==position())return false;
        SendMessageW(control,TBM_SETPOS,TRUE,value);
        if(volume)audioChanged(control);
        InvalidateRect(control,nullptr,FALSE);
        return true;
    };
    const auto follow=[&]{
        RECT area{};
        GetClientRect(control,&area);
        const auto [left,right]=controlLevelTrack(area,p(volume?7:27),p(50));
        move(sliderPositionAt(left,right,0,100,GET_X_LPARAM(l)));
    };
    switch(msg){
    case WM_NCDESTROY:
        if(brightnessDrag==control)brightnessDrag=nullptr;
        remainder=0;
        if(dropdownAccessibility)dropdownAccessibility->ClearHwndProps(control,
            static_cast<DWORD>(OBJID_CLIENT),CHILDID_SELF,&PROPID_ACC_NAME,1);
        RemovePropW(control,ui::surfaceWheelControl);
        return false;
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        // As for the other controls, the focus outline is for the keyboard.
        SendMessageW(GetAncestor(control,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        if(IsWindowEnabled(control)){
            SetFocus(control);
            SetCapture(control);
            if(GetCapture()==control){
                if(!volume&&brightnessDrag!=control){
                    brightnessDrag=control;
                    brightnessDragStart=position();
                }
                follow();
            }
        }
        return true;
    case WM_MOUSEMOVE:
        if(GetCapture()!=control)return false;
        follow();
        return true;
    case WM_LBUTTONUP:
        if(GetCapture()!=control)return false;
        follow();
        if(brightnessDrag==control){
            brightnessDrag=nullptr;
            if(position()!=brightnessDragStart)audioChanged(control);
        }
        ReleaseCapture();
        return true;
    case WM_CANCELMODE:
        if(GetCapture()==control)ReleaseCapture();
        return false;
    case WM_CAPTURECHANGED:
        if(brightnessDrag==control){
            brightnessDrag=nullptr;
            move(brightnessDragStart);
        }
        return false;
    case WM_MOUSEWHEEL:{
        if(!IsWindowEnabled(control)||GetCapture()==control)return true;
        const int step=controlSliderWheelStep(GET_WHEEL_DELTA_WPARAM(w),remainder);
        if(step&&move(position()+step)&&!volume)audioChanged(control);
        return true;
    }
    default:return false;
    }
}

// The pointer reaches a button's drawn pixels or, through the keyed ones, the input window behind, so
// the hovered button follows the cursor position rather than either window's messages.
void App::updateControlHover() {
    if(!controlOverview())return;
    POINT cursor{};
    GetCursorPos(&cursor);
    const auto top=WindowFromPoint(cursor);
    HWND next{};
    if(top==dropdown||GetParent(top)==dropdown||dropdownSurface.isInputWindow(top))next=childAt(dropdown,cursor);
    if(next==dropdownHover)return;
    const auto previous=std::exchange(dropdownHover,next);
    hideTip(controlTip);
    syncSurface(dropdown);
    if(previous&&IsWindow(previous))InvalidateRect(previous,nullptr,FALSE);
    if(!next)return;
    InvalidateRect(next,nullptr,FALSE);
    const int choice=GetDlgCtrlID(next)-detail;
    if(choice==31||choice==33||GetCapture()||dropdownAlpha()!=255)return;
    controlTip.lines[0]=windowText(next);
    controlTip.lines[1]=choice==10?radio.networkStatus():choice==11?radio.bluetooth:std::wstring{};
    RECT bounds{};
    if(GetWindowRect(next,&bounds))placeTip(controlTip,(bounds.left+bounds.right)/2,bounds.bottom+p(4),p(300));
}

void App::showControlPage(ControlPage next,int focus) {
    requestedControlPage=controlPage=next;
    if(animationsEnabled())presentDropdown(ui::panelEntrance(true));
    audio.clear();
    if(next==ControlPage::mixer)audio=audioStreams();
    panelWidgets();
    layoutDropdown();
    if(GetForegroundWindow()==dropdown)SetFocus(GetDlgItem(dropdown,detail+focus));
    startDropdown(true,true);
}

bool App::controlKey(const MSG& msg) {
    if(panel!=Panel::control||(msg.hwnd!=dropdown&&!IsChild(dropdown,msg.hwnd)))return false;
    const bool arrow=msg.wParam>=VK_LEFT&&msg.wParam<=VK_DOWN;
    if(msg.wParam!=VK_RETURN&&(!controlOverview()||!arrow))return false;
    wchar_t name[24]{};
    GetClassNameW(msg.hwnd,name,static_cast<int>(std::size(name)));
    const bool button=equal(name,L"Button");
    if(msg.wParam==VK_RETURN&&button){
        if(!(msg.lParam&(1LL<<30))&&IsWindowEnabled(msg.hwnd))SendMessageW(msg.hwnd,BM_CLICK,0,0);
        return true;
    }
    // Trackbars keep their native key controls. The overview buttons navigate by position.
    if(!arrow||(msg.hwnd!=dropdown&&!button))return false;
    RECT from{};
    if(msg.hwnd!=dropdown) GetWindowRect(msg.hwnd,&from);
    const bool vertical=msg.wParam==VK_UP||msg.wParam==VK_DOWN;
    const int direction=msg.wParam==VK_LEFT||msg.wParam==VK_UP?-1:1;
    HWND next{};
    int best=INT_MAX;
    for(const auto control:panelChildren){
        RECT to{};
        if(control==msg.hwnd||!IsWindowVisible(control)||!IsWindowEnabled(control)||!GetWindowRect(control,&to))continue;
        const int dx=(to.left+to.right-from.left-from.right)/2;
        const int dy=(to.top+to.bottom-from.top-from.bottom)/2;
        const int ahead=direction*(vertical?dy:dx),across=std::abs(vertical?dx:dy);
        if(msg.hwnd==dropdown){next=control;break;}
        if(ahead>0&&ahead+4*across<best){next=control;best=ahead+4*across;}
    }
    if(next){
        SendMessageW(dropdown,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
        SetFocus(next);
    }
    return true;
}
} // namespace dx
