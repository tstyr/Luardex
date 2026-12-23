// The control centre overview. Groups and tiles are plates in the material layer, so that they stay
// translucent; the child windows draw icons, text and the lines of the levels over them.
// See docs/design/topbar-redesign.md.
#include "app/app.h"
#include "app/panels/control_rows.h"
#include "graphics/control_input.h"
#include "services/audio_endpoint.h"
#include <oleacc.h>
#include <windowsx.h>

namespace dx {
namespace {
constexpr int hoverMs=120,pressMs=80;
constexpr UINT oneLine=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
}

SIZE controlTileSize(ControlTile::Kind kind) {
    using Kind=ControlTile::Kind;
    const auto rows=controlLayout(false,false,1);
    const auto& box=kind==Kind::connection?rows.network:kind==Kind::action?rows.actions[0]:
        kind==Kind::settings?rows.settings:kind==Kind::plugin?rows.plugins[0]:kind==Kind::more?rows.pluginAll:rows.mute;
    return {box.w,box.h};
}

// What is on screen, which the values of a moment later may no longer ask for.
ControlLayout App::controlCenterLayout() const {
    return controlLayout(GetDlgItem(dropdown,detail+33)!=nullptr,!radio.battery.empty(),shownQuickActions.size());
}

SIZE App::controlCenterSize() const {
    return {ControlLayout::width,controlCenterLayout().height};
}

// Child creation order is the keyboard order, so it follows the panel from the top.
void App::controlCenterWidgets() {
    shownQuickActions=quickActionsSeen;
    // The page of the networks goes on with what is known here. A search is left to that page.
    if(!wifi.isOpen()&&!radio.usesEthernet())wifi.open(bar,wifiReady,windowsWifi,WifiSearch::later);
    const auto rows=controlLayout(radio.brightness>=0,!radio.battery.empty(),shownQuickActions.size());
    const auto add=[&](const std::wstring& name,int id,const ControlBox& box){
        const auto handle=button(dropdown,name.c_str(),detail+id,box.x,box.y,box.w,box.h);
        panelChildren.push_back(handle);
        return handle;
    };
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
    controlCards={networkCard(radio,*wifi.snapshot()),bluetoothCard(radio)};
    add(L"",10,rows.network);
    add(L"",11,rows.bluetooth);
    add(L"設定",13,rows.settings);
    for(size_t i=0;i<controlActions.size();++i)add(controlActions[i].name,controlActions[i].id,rows.actions[i]);
    add(L"",8,rows.mute);
    slider=level(L"システム音量",31,rows.volume,0);
    if(radio.brightness>=0)level(L"ディスプレイの明るさ",33,rows.brightness,radio.brightness);
    for(size_t i=0;i<std::min(shownQuickActions.size(),rows.plugins.size());++i)
        add(L"",pluginTileFirst+static_cast<int>(i),rows.plugins[i]);
    if(shownQuickActions.size()>rows.plugins.size())add(L"すべて表示",pluginTilesAll,rows.pluginAll);
    nameControls();
    followVolume();
}

// What a screen reader says of the tiles whose state changes.
void App::nameControls() {
    const auto name=[&](int id,const std::wstring& text){
        const auto control=GetDlgItem(dropdown,detail+id);
        if(control&&windowText(control)!=text)SetWindowTextW(control,text.c_str());
    };
    name(10,controlCards[0].caption+L"、"+controlCards[0].status);
    name(11,controlCards[1].caption+L"、"+controlCards[1].status);
    for(size_t i=0;i<shownQuickActions.size()&&i<4;++i)
        name(pluginTileFirst+static_cast<int>(i),shownQuickActions[i].label+L"、"+quickActionLine(shownQuickActions[i]));
}

// The connections changed: only the cards are drawn again, and the controls stay.
void App::controlCardsChanged() {
    if(!controlOverview())return;
    const std::array now{networkCard(radio,*wifi.snapshot()),bluetoothCard(radio)};
    for(size_t i=0;i<now.size();++i)if(now[i]!=controlCards[i]){
        controlCards[i]=now[i];
        InvalidateRect(GetDlgItem(dropdown,detail+10+static_cast<int>(i)),nullptr,FALSE);
    }
    nameControls();
}

// The default output may be changed by keys, other programs or a plug, so the tick asks for it while it is shown.
void App::followVolume() {
    if(!controlOverview())return;
    const auto level=GetDlgItem(dropdown,detail+31),toggle=GetDlgItem(dropdown,detail+8);
    if(!level||!toggle||GetCapture()==level)return;
    float volume{};
    bool mute{};
    const bool available=SUCCEEDED(defaultVolume(volume,mute));
    const auto value=static_cast<LRESULT>(available?std::lround(volume*100):0);
    const auto* caption=available&&mute?L"消音解除":L"消音";
    const bool same=SendMessageW(level,TBM_GETPOS,0,0)==value&&volumeMuted==(available&&mute)&&
        (IsWindowEnabled(level)!=FALSE)==available&&windowText(toggle)==caption;
    if(same)return;
    volumeMuted=available&&mute;
    SendMessageW(level,TBM_SETPOS,TRUE,value);
    if(!available&&(GetFocus()==level||GetFocus()==toggle))SetFocus(dropdown);
    EnableWindow(level,available);
    EnableWindow(toggle,available);
    SetWindowTextW(toggle,caption);
    syncSurface(dropdown);
    InvalidateRect(level,nullptr,FALSE);
    InvalidateRect(toggle,nullptr,FALSE);
}

// Plugins report through here whatever they do, so only what the tiles say is compared.
void App::quickActionsChanged() {
    if(quickActionPage()){
        showList(quickActionRows(quickActionsSeen),L"実行できるプラグインの操作はありません");
        return;
    }
    if(!controlOverview())return;
    if(quickActionsSeen==shownQuickActions)return;
    if(!sameQuickActions(quickActionsSeen,shownQuickActions)){
        // Other tiles: built anew once nothing is held and the panel rests.
        refreshRadioPanel=true;
        refreshOverview();
        return;
    }
    for(size_t i=0;i<quickActionsSeen.size()&&i<4;++i)if(quickActionsSeen[i]!=shownQuickActions[i])
        InvalidateRect(GetDlgItem(dropdown,detail+pluginTileFirst+static_cast<int>(i)),nullptr,FALSE);
    shownQuickActions=quickActionsSeen;
    nameControls();
}

void App::refreshOverview() {
    if(!refreshRadioPanel||dropdownVisual.motion.started||GetCapture())return;
    refreshRadioPanel=false;
    if(!controlOverview())return;
    panelWidgets(true);
    layoutDropdown();
    updateControlHover();
}

void App::pressPluginTile(int tile) {
    if(tile<0||tile>=static_cast<int>(shownQuickActions.size()))return;
    // Copies: the answer of the plugin may replace them during the call.
    const auto plugin=shownQuickActions[tile].plugin,id=shownQuickActions[tile].id;
    runPluginQuickAction(plugin,id);
}

void App::quickActionPressed(const ListRow& pressed) {
    const auto actions=quickActionsSeen; // A copy: the answer may replace them during the call.
    if(!stillOffered(quickActionRows(actions),pressed))return;
    for(const auto& action:actions)if(quickActionKey(action)==pressed.key)runPluginQuickAction(action.plugin,action.id);
}

// Another page of the panel: its material takes the new size at once and the content fades in.
void App::turnControlPage(ControlPage next) {
    const auto opener=[](ControlPage page){
        return page==ControlPage::output?9:page==ControlPage::network?10:page==ControlPage::radio?11:page==ControlPage::mixer?17:
            page==ControlPage::plugins?pluginTilesAll:0;
    };
    const auto previous=std::exchange(controlPage,next);
    const bool focused=IsChild(dropdown,GetFocus())!=FALSE;
    const bool fade=dropdownGlass&&!full&&motionFrequency&&animationsEnabled()&&!dropdownVisual.motion.started&&
        dropdownVisual.pose.opacity==1&&IsWindowVisible(dropdown);
    if(fade)presentDropdown(ui::pageEntrance());
    if(next==ControlPage::network)wifi.scan(); // The overview only watched. Where none is open, the page searches as it opens.
    if(next==ControlPage::overview)requestRadios(); // The cards must not tell what was so before the page was visited.
    panelWidgets();
    layoutDropdown();
    // The keyboard goes on from the way back, and from the tile that led here.
    if(focused)if(const auto control=GetDlgItem(dropdown,detail+(next==ControlPage::overview?opener(previous):25)))SetFocus(control);
    updateControlHover();
    if(!fade)return;
    RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    dropdownVisual.motion={dropdownVisual.pose,ui::panelTarget(true,false),ui::pageDuration,0,now.QuadPart,now.QuadPart,0};
    scheduleFrame();
    if(!frameArmed){
        dropdownVisual.motion.started=0;
        presentDropdown(ui::panelTarget(true,false));
    }
}

// Veils of white on dark and of the text colour on light; system colours under high contrast.
ui::Plate App::controlPlate(const ControlBox& box,int radius,ControlVeil veil) const {
    const auto c=palette();
    const bool light=lightTheme();
    const RECT area{p(box.x),p(box.y),p(box.x)+p(box.w),p(box.y)+p(box.h)};
    if(highContrast())return {area,p(radius),veil==ControlVeil::hover?c.hover:veil==ControlVeil::on?c.track:c.card,255};
    const auto alpha=[&]()->int{
        switch(veil){
        case ControlVeil::hover:return light?13:18;
        case ControlVeil::group:return light?14:18;
        default:return light?26:31;
        }
    }();
    return {area,p(radius),light?c.text:RGB(255,255,255),static_cast<BYTE>(alpha)};
}

// hover: 0 to 1, and up to 2 while pressed.
void App::addControlPlates(std::vector<ui::Plate>& plates,const ControlBox& box,const ControlTile& tile,double hover) const {
    using Kind=ControlTile::Kind;
    const int radius=tile.kind==Kind::connection||tile.kind==Kind::plugin?controlTileRadius:controlActionRadius;
    if(tile.kind!=Kind::mute&&tile.kind!=Kind::settings&&tile.kind!=Kind::more)plates.push_back(controlPlate(box,radius,ControlVeil::group));
    else if(tile.active)plates.push_back(controlPlate(box,radius,ControlVeil::on));
    if(hover<=0||tile.disabled)return;
    auto veil=controlPlate(box,radius,ControlVeil::hover);
    if(!highContrast())veil.alpha=static_cast<BYTE>(std::min(255L,std::lround(veil.alpha*hover)));
    if(veil.alpha)plates.push_back(veil);
}

std::vector<ui::Plate> App::controlCenterPlates() const {
    using Kind=ControlTile::Kind;
    const auto rows=controlCenterLayout();
    std::vector<ui::Plate> plates;
    plates.reserve(16);
    const auto add=[&](const ControlBox& box,Kind kind,int id,bool active=false){
        const auto control=GetDlgItem(dropdown,detail+id);
        ControlTile tile;
        tile.kind=kind;tile.active=active;tile.disabled=control&&!IsWindowEnabled(control);
        addControlPlates(plates,box,tile,controlGlow(control));
    };
    add(rows.network,Kind::connection,10);
    add(rows.bluetooth,Kind::connection,11);
    add(rows.settings,Kind::settings,13);
    for(size_t i=0;i<controlActions.size();++i)add(rows.actions[i],Kind::action,controlActions[i].id);
    plates.push_back(controlPlate(rows.levels,controlTileRadius,ControlVeil::group));
    add(rows.mute,Kind::mute,8,volumeMuted);
    for(size_t i=0;i<std::min(shownQuickActions.size(),rows.plugins.size());++i)
        add(rows.plugins[i],Kind::plugin,pluginTileFirst+static_cast<int>(i));
    if(shownQuickActions.size()>rows.plugins.size())add(rows.pluginAll,Kind::more,pluginTilesAll);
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
    const ui::LabelOrigin origin(targetArea);
    if(dropdownGlass){
        std::vector<DWORD> under(static_cast<size_t>(w)*h);
        if(dropdownSurface.underlay(surfaceArea,under)){
            ui::paintOverUnderlay(target,targetArea,under,paintKey,true,paint);
            return;
        }
    }
    paintOnPlates(target,targetArea,surfaceArea,dropdownPlates(),paint);
}

void App::drawControlCenter(HDC dc,RECT area) {
    const auto c=palette();
    const auto rows=controlCenterLayout();
    // Without the material layer the plates are painted here, under the children.
    if(!dropdownGlass)paintOnDropdown(dc,area,area,[](HDC,RECT){});
    const auto write=[&](const ControlBox& box,const std::function<void(HDC,RECT)>& paint){
        const RECT at{p(box.x),p(box.y),p(box.x)+p(box.w),p(box.y)+p(box.h)};
        paintOnDropdown(dc,at,at,paint);
    };
    if(GetDlgItem(dropdown,detail+33))write(rows.brightnessIcon,[&](HDC out,RECT r){
        ui::icon(out,Glyph::brightness,symbolAt((width(r)-p(18))/2,(height(r)-p(18))/2,p(18)),c.quiet);
    });
    if(!radio.battery.empty())write(rows.battery,[&](HDC out,RECT r){
        ui::icon(out,Glyph::battery,symbolAt(p(10),(height(r)-p(16))/2,p(16)),c.quiet);
        surfaceText(out,radio.battery,{p(38),0,r.right,r.bottom},smallFont,c.quiet);
    });
    if(!shownQuickActions.empty())write(rows.pluginTitle,[&](HDC out,RECT r){
        surfaceText(out,L"プラグイン",r,smallFont,c.quiet);
    });
}

ControlTile App::controlTile(int choice) const {
    using Kind=ControlTile::Kind;
    using Leads=ControlTile::Leads;
    ControlTile tile;
    if(choice==10||choice==11){
        const auto& card=controlCards[static_cast<size_t>(choice-10)];
        tile={Kind::connection,card.glyph,card.caption,card.status,card.active};
        tile.leads=Leads::page;tile.bars=card.bars;
    }else if(choice==8)tile={Kind::mute,volumeMuted?Glyph::muted:Glyph::sound,{},{},volumeMuted};
    else if(choice==13)tile={Kind::settings,Glyph::settings};
    else if(choice==pluginTilesAll)tile={Kind::more,Glyph::chevron,L"すべて表示"};
    else if(choice>=pluginTileFirst&&choice<pluginTileFirst+static_cast<int>(shownQuickActions.size())){
        const auto& action=shownQuickActions[static_cast<size_t>(choice-pluginTileFirst)];
        tile={Kind::plugin,Glyph::apps,action.label,quickActionLine(action)};
        tile.symbol=action.glyph;tile.disabled=!action.enabled;
    }else for(const auto& action:controlActions)if(action.id==choice){
        tile={Kind::action,action.glyph,action.caption};
        tile.leads=action.leads;
    }
    return tile;
}

bool App::drawControlCenterButton(const DRAWITEMSTRUCT& item) {
    if(!controlOverview()||GetParent(item.hwndItem)!=dropdown)return false;
    auto tile=controlTile(static_cast<int>(item.CtlID)-detail);
    if(tile.kind==ControlTile::Kind::connection&&tile.caption.empty())return false;
    tile.disabled|=(item.itemState&ODS_DISABLED)!=0;
    tile.focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
        !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    RECT client{};
    GetClientRect(item.hwndItem,&client);
    RECT surface=client;
    MapWindowPoints(item.hwndItem,dropdown,reinterpret_cast<POINT*>(&surface),2);
    paintOnDropdown(item.hDC,client,surface,[&](HDC dc,RECT r){drawControlTile(dc,r,tile);});
    return true;
}

// The room for the second line of a tile: the tip tells what does not fit.
int App::controlTileText(const ControlTile& tile,int wide) const {
    return wide-p(tile.kind==ControlTile::Kind::connection?42+26:42+10);
}

// Draws over the tile's plates. r starts at the origin.
void App::drawControlTile(HDC dc,RECT r,const ControlTile& tile) const {
    const auto c=palette();
    const auto ink=tile.disabled?c.quiet:c.text;
    const int middle=static_cast<int>(height(r))/2;
    int radius=p(controlActionRadius);
    switch(tile.kind){
    case ControlTile::Kind::connection:case ControlTile::Kind::plugin:{
        radius=p(controlTileRadius);
        const auto tint=tile.active?c.accent:c.quiet;
        const auto at=symbolAt(p(12),middle-p(10),p(20));
        if(tile.symbol){
            const wchar_t text[]{tile.symbol,0};
            ui::label(dc,text,at,pluginIconFont,tile.disabled?c.quiet:c.text,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
        }else if(tile.bars>=0)ui::signal(dc,at,tile.bars,tint,ui::mix(c.quiet,c.base,.65));
        else ui::icon(dc,tile.glyph,at,tint);
        const int left=p(42),right=left+controlTileText(tile,static_cast<int>(width(r)));
        ui::label(dc,tile.caption,{left,middle-p(20),right,middle},font,ink,oneLine);
        // In use is told by the stronger text as well, not by the colour alone.
        ui::label(dc,tile.status,{left,middle,right,middle+p(18)},smallFont,tile.active?c.text:c.quiet,oneLine);
        if(tile.leads!=ControlTile::Leads::nowhere)
            ui::icon(dc,Glyph::chevron,symbolAt(static_cast<int>(width(r))-p(24),middle-p(7),p(14)),c.quiet);
        break;
    }
    case ControlTile::Kind::action:{
        const int size=p(18);
        ui::icon(dc,tile.glyph,symbolAt((width(r)-size)/2,p(11),size),ink);
        ui::label(dc,tile.caption,{p(2),p(34),r.right-p(2),p(52)},smallFont,tile.disabled?c.quiet:c.text,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        if(tile.leads!=ControlTile::Leads::nowhere)
            ui::icon(dc,tile.leads==ControlTile::Leads::page?Glyph::chevron:Glyph::outside,
                symbolAt(static_cast<int>(width(r))-p(16),p(6),p(10)),c.quiet);
        break;
    }
    case ControlTile::Kind::more:{
        const int size=p(12),right=static_cast<int>(width(r))-p(8);
        ui::label(dc,tile.caption,{p(8),0,right-size-p(3),r.bottom},smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
        ui::icon(dc,tile.glyph,symbolAt(right-size,middle-size/2,size),c.quiet);
        break;
    }
    case ControlTile::Kind::settings:case ControlTile::Kind::mute:{
        const int size=p(18);
        ui::icon(dc,tile.glyph,symbolAt((width(r)-size)/2,(height(r)-size)/2,size),
            tile.active?c.text:c.quiet);
        break;
    }
    }
    if(highContrast())ui::card(dc,r,radius,CLR_INVALID,c.line);
    if(tile.focused)ui::card(dc,r,radius,CLR_INVALID,c.focus);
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
        GetFocus()==control&&!(SendMessageW(control,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS),!IsWindowEnabled(control),
        GetCapture()==control};
}

// The line of a level within its control; the number stands at its right.
RECT App::controlLevelLine(RECT area,bool held) const {
    area.right-=p(48);
    return sliderTrack(area,p(8),p(held?6:4));
}

// Draws over the plate of its group. r starts at the origin.
void App::drawControlLevel(HDC dc,RECT r,const ControlLevel& level) const {
    const auto c=palette();
    const auto line=controlLevelLine(r,level.held);
    const int thick=static_cast<int>(height(line)),middle=(line.top+line.bottom)/2,knob=p(level.held?7:6);
    const int x=line.left+MulDiv(static_cast<int>(width(line)),level.value,100);
    ui::card(dc,line,std::max(1,thick/2),c.track);
    if(!level.disabled){
        if(level.value)ui::card(dc,{line.left,line.top,x+1,line.bottom},std::max(1,thick/2),level.muted?c.quiet:c.accent);
        ui::card(dc,{x-knob,middle-knob,x+knob+1,middle+knob+1},knob,level.muted?c.quiet:c.text);
    }
    // Muted is told by a word, not by the colour alone.
    ui::label(dc,level.disabled?L"—":level.muted?L"消音":std::to_wstring(level.value)+L"%",
        {r.right-p(48),r.top,r.right-p(6),r.bottom},font,level.disabled||level.muted?c.quiet:c.text,
        DT_SINGLELINE|DT_VCENTER|DT_RIGHT|DT_NOCLIP);
    if(level.focused)ui::card(dc,{r.left+1,r.top+p(3),r.right-1,r.bottom-p(3)},p(8),CLR_INVALID,c.focus);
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
        const auto line=controlLevelLine(area,false);
        move(controlLevelAt(line.left,line.right,GET_X_LPARAM(l)));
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
                InvalidateRect(control,nullptr,FALSE); // The knob is larger while it is held.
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
        InvalidateRect(control,nullptr,FALSE);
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

// How strongly a control answers to the pointer: 0, 1 under it and 2 while pressed.
double App::controlGlow(HWND control) const {
    if(!control)return 0;
    for(const auto& glow:controlGlows)if(glow.control==control)return glow.now;
    return 0;
}

void App::glowControl(HWND control) {
    if(!control||!plateHover()||GetParent(control)!=dropdown)return;
    wchar_t type[16]{};
    GetClassNameW(control,type,static_cast<int>(std::size(type)));
    const bool pressed=!lstrcmpiW(type,L"Button")&&(SendMessageW(control,BM_GETSTATE,0,0)&BST_PUSHED);
    const double to=(control==dropdownHover?1.:0.)+(pressed?1.:0.);
    auto glow=std::find_if(controlGlows.begin(),controlGlows.end(),[&](const ControlGlow& g){return g.control==control;});
    if(glow==controlGlows.end()){
        if(!to)return;
        glow=controlGlows.insert(controlGlows.end(),{control});
    }
    if(glow->to==to)return;
    LARGE_INTEGER now{};
    const bool timed=animationsEnabled()&&motionFrequency&&QueryPerformanceCounter(&now);
    const int span=std::max(glow->to,to)>1?pressMs:hoverMs;
    *glow={control,glow->now,to,timed?glow->now:to,timed?now.QuadPart:0,span};
    if(timed){
        scheduleFrame();
        if(frameArmed)return;
        glow->now=to;glow->started=0;
    }
    const auto drawn=glow->control;
    if(!to)controlGlows.erase(glow);
    syncSurface(dropdown);
    InvalidateRect(drawn,nullptr,FALSE);
}

bool App::controlGlowing() const {
    return std::any_of(controlGlows.begin(),controlGlows.end(),[](const ControlGlow& glow){return glow.started!=0;});
}

void App::animateControlGlow(long long now) {
    if(!controlGlowing())return;
    std::vector<HWND> moved;
    for(auto& glow:controlGlows)if(glow.started){
        const double t=std::clamp((now-glow.started)*1000./motionFrequency*motionSpeed/glow.span,0.,1.);
        glow.now=std::lerp(glow.from,glow.to,ui::ease(t));
        if(t>=1)glow.started=0;
        moved.push_back(glow.control);
    }
    std::erase_if(controlGlows,[](const ControlGlow& glow){return !glow.started&&!glow.to;});
    syncSurface(dropdown);
    for(const auto control:moved)InvalidateRect(control,nullptr,FALSE);
}

// The pointer reaches a button's drawn pixels or, through the keyed ones, the input window behind, so
// the hovered button follows the cursor position rather than either window's messages.
void App::updateControlHover() {
    if(!plateHover())return;
    POINT cursor{};
    GetCursorPos(&cursor);
    const auto top=WindowFromPoint(cursor);
    HWND next{};
    if(top==dropdown||GetParent(top)==dropdown||dropdownSurface.isInputWindow(top))next=childAt(dropdown,cursor);
    if(next==dropdownHover)return;
    const auto previous=std::exchange(dropdownHover,next);
    if(previous&&IsWindow(previous))glowControl(previous);
    if(next)glowControl(next);
    hideTip(trayTip);
    KillTimer(bar,controlTipTimer);
    if(next&&controlOverview())SetTimer(bar,controlTipTimer,420,nullptr);
}

// What the tile under the pointer has no room for.
void App::showControlTip() {
    KillTimer(bar,controlTipTimer);
    if(!controlOverview()||!dropdownHover||GetCapture()||dropdownVisual.pose.opacity<1)return;
    const int id=GetDlgCtrlID(dropdownHover)-detail;
    RECT area{};
    GetWindowRect(dropdownHover,&area);
    std::wstring first,second;
    if(id==10||id==11){
        const auto tile=controlTile(id);
        if(ui::textWidth(tile.status,smallFont)>controlTileText(tile,static_cast<int>(width(area))))first=tile.status;
    }else if(id>=pluginTileFirst&&id<pluginTileFirst+static_cast<int>(shownQuickActions.size())){
        const auto& action=shownQuickActions[static_cast<size_t>(id-pluginTileFirst)];
        first=action.description.empty()?action.label:action.description;
        second=action.message;
    }else if(id==13||id==8)first=windowText(dropdownHover);
    else for(const auto& action:controlActions)if(action.id==id)first=action.name;
    if(first.empty())return;
    trayTip.lines={first,second};
    placeTip(trayTip,(area.left+area.right)/2,area.bottom+p(4),p(290));
}
} // namespace dx
