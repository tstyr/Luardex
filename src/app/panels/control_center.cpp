// The control centre overview. Groups, circles and slider tracks are plates in the material layer, so
// that they stay translucent; the child windows draw accent fills, icons and text over them.
// See docs/design/topbar-redesign.md.
#include "app/app.h"
#include "app/panels/control_rows.h"
#include "graphics/control_input.h"
#include "services/audio_endpoint.h"
#include <oleacc.h>
#include <windowsx.h>

namespace dx {
namespace {
constexpr int circle=44,dot=40,capsule=controlLevelHeight;
}

SIZE controlTileSize(ControlTile::Kind kind) {
    using Kind=ControlTile::Kind;
    const auto rows=controlLayout(false,false,1,INT_MAX,true);
    const auto& box=kind==Kind::connection?rows.network:kind==Kind::action?rows.actions[0]:
        kind==Kind::settings?rows.settings:kind==Kind::plugin?rows.plugins[0]:kind==Kind::more?rows.pluginAll:
        kind==Kind::scene?rows.scenes[0]:rows.mute;
    return {box.w,box.h};
}

// The parts for what is known now, in the room that layoutDropdown() leaves a panel below the bar.
ControlLayout App::fittingControlRows() const {
    const int room=std::max(0,dropdownRoom())*96/static_cast<int>(scaledDpi(dpi,cfg.uiScale));
    return controlLayout(radio.brightness>=0,radio.battery.present(),shownQuickActions.size(),room,!safe,galleryOffered(),cfg.ownScenes.size());
}

// The bar, the work area or the scale moved: built anew where that changes what fits.
void App::fitControlCenter() {
    if(!controlOverview())return;
    if(fittingControlRows()==controlRows){layoutDropdown();return;}
    refreshRadioPanel=true;
    refreshOverview();
}

SIZE App::controlCenterSize() const {
    return {ControlLayout::width,controlRows.height};
}

// Child creation order is the keyboard order, so it follows the panel from the top.
void App::controlCenterWidgets() {
    shownQuickActions=quickActionsSeen;
    // The page of the networks goes on with what is known here. A search is left to that page.
    if(!wifi.isOpen()&&!radio.usesEthernet())wifi.open(bar,wifiReady,windowsWifi,WifiSearch::later);
    controlRows=fittingControlRows();
    const auto& rows=controlRows;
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
    if(rows.allOnTop)add(L"プラグインの操作をすべて表示",pluginTilesAll,rows.pluginAll);
    if(rows.showStore)add(uiText(L"プラグインストア"),controlStore,rows.store);
    add(L"設定",13,rows.settings);
    add(L"",10,rows.network);
    add(L"",11,rows.bluetooth);
    for(size_t i=0;i<controlActions.size();++i)add(controlActions[i].name,controlActions[i].id,rows.actions[i]);
    if(rows.showScenes)for(size_t i=0;i<rows.scenes.size();++i)add(L"",sceneFirst+static_cast<int>(i),rows.scenes[i]);
    for(size_t i=0;i<rows.ownCount;++i)add(L"",ownSceneFirst+static_cast<int>(i),rows.own[i]);
    slider=level(L"システム音量",31,rows.volume,0);
    add(L"",8,rows.mute);
    if(radio.brightness>=0)level(L"ディスプレイの明るさ",33,rows.brightness,radio.brightness);
    if(rows.all&&!rows.allOnTop)add(L"すべて表示",pluginTilesAll,rows.pluginAll);
    for(size_t i=0;i<rows.cards;++i)add(L"",pluginTileFirst+static_cast<int>(i),rows.plugins[i]);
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
    for(size_t i=0;i<sceneOrder.size();++i)
        name(sceneFirst+static_cast<int>(i),L"シーン、"+sceneName(sceneOrder[i])+(sceneOrder[i]==activeLayout?L"、選択中":L""));
    const auto& own=cfg.ownScenes;
    const auto on=std::find_if(own.begin(),own.end(),[&](const auto& each){return ownSceneShown(each,cfg);});
    ownSceneOn=on==own.end()?-1:static_cast<int>(on-own.begin());
    for(size_t i=0;i<own.size();++i)
        name(ownSceneFirst+static_cast<int>(i),uiText(L"自分のシーン")+L"、"+own[i].name+(static_cast<int>(i)==ownSceneOn?L"、選択中":L""));
    for(size_t i=0;i<shownQuickActions.size()&&i<4;++i)
        name(pluginTileFirst+static_cast<int>(i),shownQuickActions[i].label+L"、"+quickActionLine(shownQuickActions[i]));
}

std::wstring App::sceneName(LayoutMode mode) const { return uiText(layoutNames[static_cast<size_t>(mode)]); }

// Another scene is in effect, whoever chose it.
void App::sceneChanged() {
    if(!controlOverview())return;
    if(fittingControlRows()!=controlRows){fitControlCenter();return;} // One was saved or removed.
    for(size_t i=0;i<cfg.ownScenes.size();++i)
        if(const auto pill=GetDlgItem(dropdown,detail+ownSceneFirst+static_cast<int>(i)))InvalidateRect(pill,nullptr,FALSE);
    for(size_t i=0;i<sceneOrder.size();++i)
        if(const auto pill=GetDlgItem(dropdown,detail+sceneFirst+static_cast<int>(i)))InvalidateRect(pill,nullptr,FALSE);
    nameControls();
}

// A scene picked by hand is locked, also over a restart. The regular one gives the choice back to the situation.
void App::chooseScene(LayoutMode mode) {
    cfg.layoutMode=static_cast<int>(mode);
    cfg.autoScene=mode==LayoutMode::regular;
    settingsChanged();
    if(tool&&toolType==Tool::settings&&!toolClosing&&page==0)rebuildSettingsPage();
    policy(); // Closes this panel where the scene hides the bar.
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
    for(size_t i=0;i<controlRows.cards;++i)if(quickActionsSeen[i]!=shownQuickActions[i])
        InvalidateRect(GetDlgItem(dropdown,detail+pluginTileFirst+static_cast<int>(i)),nullptr,FALSE);
    shownQuickActions=quickActionsSeen;
    nameControls();
}

void App::followBattery() {
    if(!controlOverview())return;
    const auto now=readBattery();
    if(now==radio.battery)return;
    refreshRadioPanel=refreshRadioPanel||now.present()!=radio.battery.present();
    radio.battery=now;
    refreshOverview();
    InvalidateRect(dropdown,nullptr,FALSE);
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
    if(highContrast())return {area,p(radius),veil==ControlVeil::hover?c.hover:veil==ControlVeil::track?c.track:c.card,255};
    const auto alpha=[&]()->int{
        switch(veil){
        case ControlVeil::hover:return light?13:18;
        case ControlVeil::group:return light?14:18;
        case ControlVeil::track:return light?20:26;
        default:return light?26:31;
        }
    }();
    return {area,p(radius),light?c.text:RGB(255,255,255),static_cast<BYTE>(alpha)};
}

void App::addControlPlates(std::vector<ui::Plate>& plates,const ControlBox& box,ControlTile::Kind kind,bool hover) const {
    using Kind=ControlTile::Kind;
    const auto surface=[&](const ControlBox& area,ControlVeil veil){
        plates.push_back(controlPlate(area,area.h/2,veil));
        if(hover)plates.push_back(controlPlate(area,area.h/2,ControlVeil::hover));
    };
    // drawControlTile centres in the scaled pixels of the button. A circle centred in DIPs and then
    // scaled can round to the next pixel, away from its icon.
    const auto circlePlate=[&](int size,int left,int top,ControlVeil veil){
        auto plate=controlPlate({box.x,box.y,size,size},size/2,veil);
        OffsetRect(&plate.area,left,top);
        plates.push_back(plate);
    };
    switch(kind){
    case Kind::connection:case Kind::plugin:{
        surface(box,ControlVeil::group);
        const int inset=(p(box.h)-p(dot))/2;
        circlePlate(dot,inset,inset,ControlVeil::circle);
        break;
    }
    case Kind::action:{
        const int left=(p(box.w)-p(circle))/2;
        circlePlate(circle,left,0,ControlVeil::circle);
        if(hover)circlePlate(circle,left,0,ControlVeil::hover);
        break;
    }
    case Kind::settings:case Kind::more:surface(box,ControlVeil::group);break;
    case Kind::mute:surface(box,ControlVeil::circle);break;
    case Kind::scene: // On the plate of the whole row.
        if(hover)plates.push_back(controlPlate({box.x+2,box.y+2,box.w-4,box.h-4},(box.h-4)/2,ControlVeil::hover));
        break;
    }
}

std::vector<ui::Plate> App::controlCenterPlates() const {
    using Kind=ControlTile::Kind;
    const auto& rows=controlRows;
    std::vector<ui::Plate> plates;
    plates.reserve(28);
    const auto add=[&](const ControlBox& box,Kind kind,int id){
        addControlPlates(plates,box,kind,dropdownHover&&GetDlgCtrlID(dropdownHover)==detail+id);
    };
    if(rows.showStore)add(rows.store,Kind::settings,controlStore);
    add(rows.settings,Kind::settings,13);
    if(rows.showBattery){
        const auto& at=rows.battery;
        plates.push_back(controlPlate({at.x,at.y,batteryBody,at.h},5,ControlVeil::circle));
        plates.push_back(controlPlate({at.x+batteryBody+1,at.y+at.h/2-2,2,4},1,ControlVeil::circle));
    }
    add(rows.network,Kind::connection,10);
    add(rows.bluetooth,Kind::connection,11);
    plates.push_back(controlPlate(rows.quick,24,ControlVeil::group));
    for(size_t i=0;i<controlActions.size();++i)add(rows.actions[i],Kind::action,controlActions[i].id);
    if(rows.showScenes){
        plates.push_back(controlPlate(rows.sceneRow,rows.sceneRow.h/2,ControlVeil::track));
        for(size_t i=0;i<rows.scenes.size();++i)add(rows.scenes[i],Kind::scene,sceneFirst+static_cast<int>(i));
    }
    if(rows.ownCount){
        plates.push_back(controlPlate(rows.ownRow,rows.ownRow.h/2,ControlVeil::track));
        for(size_t i=0;i<rows.ownCount;++i)add(rows.own[i],Kind::scene,ownSceneFirst+static_cast<int>(i));
    }
    plates.push_back(controlPlate(rows.volume,capsule/2,ControlVeil::track));
    add(rows.mute,Kind::mute,8);
    if(GetDlgItem(dropdown,detail+33))plates.push_back(controlPlate(rows.brightness,capsule/2,ControlVeil::track));
    for(size_t i=0;i<rows.cards;++i)
        add(rows.plugins[i],Kind::plugin,pluginTileFirst+static_cast<int>(i));
    if(rows.all)add(rows.pluginAll,Kind::more,pluginTilesAll);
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
    const auto& rows=controlRows;
    // Without the material layer the plates are painted here, under the children.
    if(!dropdownGlass)paintOnDropdown(dc,area,area,[](HDC,RECT){});
    const auto write=[&](const ControlBox& box,const std::function<void(HDC,RECT)>& paint){
        const RECT at{p(box.x),p(box.y),p(box.x)+p(box.w),p(box.y)+p(box.h)};
        paintOnDropdown(dc,at,at,paint);
    };
    if(rows.showBattery&&radio.battery.present())
        write(rows.battery,[&](HDC out,RECT r){drawControlBattery(out,r,radio.battery);});
    if(!shownQuickActions.empty()&&!rows.allOnTop)write(rows.pluginTitle,[&](HDC out,RECT r){
        surfaceText(out,L"プラグイン",r,smallFont,c.quiet);
    });
}

ControlTile App::controlTile(int choice) const {
    using Kind=ControlTile::Kind;
    ControlTile tile;
    if(choice==10||choice==11){
        const auto& card=controlCards[static_cast<size_t>(choice-10)];
        tile={Kind::connection,card.glyph,card.caption,card.status,card.active};
        tile.bars=card.bars;
    }else if(choice==8)tile={Kind::mute,Glyph::sound,{},{},volumeMuted};
    else if(choice==13)tile={Kind::settings,Glyph::settings};
    else if(choice==controlStore)tile={Kind::settings,Glyph::store};
    else if(choice>=sceneFirst&&choice<sceneFirst+static_cast<int>(sceneOrder.size())){
        const auto mode=sceneOrder[static_cast<size_t>(choice-sceneFirst)];
        tile={Kind::scene,{},sceneName(mode),{},mode==activeLayout};
    }
    else if(choice>=ownSceneFirst&&choice<ownSceneFirst+static_cast<int>(cfg.ownScenes.size()))
        tile={Kind::scene,{},cfg.ownScenes[static_cast<size_t>(choice-ownSceneFirst)].name,{},choice-ownSceneFirst==ownSceneOn};
    // At the top it has no heading beside it, so it says where it leads.
    else if(choice==pluginTilesAll)tile={Kind::more,Glyph::chevron,controlRows.allOnTop?L"プラグイン":L"すべて表示"};
    else if(choice>=pluginTileFirst&&choice<pluginTileFirst+static_cast<int>(shownQuickActions.size())){
        const auto& action=shownQuickActions[static_cast<size_t>(choice-pluginTileFirst)];
        tile={Kind::plugin,Glyph::apps,action.label,quickActionLine(action)};
        tile.symbol=action.glyph;tile.disabled=!action.enabled;
    }else for(const auto& action:controlActions)if(action.id==choice)tile={Kind::action,action.glyph,action.caption};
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

// The room for the text of a card, which follows its circle: the tip tells what does not fit.
int App::controlTileText(const ControlTile& tile,int wide) const {
    return wide-(p(controlTileSize(tile.kind).cy)-p(dot))/2-p(dot)-p(8)-p(10);
}

// Draws over the tile's plates. r starts at the origin.
void App::drawControlTile(HDC dc,RECT r,const ControlTile& tile) const {
    const auto c=palette();
    const auto onAccent=lightTheme()?c.card:c.base;
    const auto ink=tile.disabled?c.quiet:c.text;
    const auto outline=[&](const RECT& shape,int radius){
        if(highContrast())ui::card(dc,shape,radius,CLR_INVALID,c.line);
        if(tile.focused)ui::card(dc,shape,radius,CLR_INVALID,c.focus);
    };
    switch(tile.kind){
    case ControlTile::Kind::connection:case ControlTile::Kind::plugin:{
        const int d=p(dot),inset=(height(r)-d)/2;
        if(tile.active)ui::card(dc,{inset,inset,inset+d+1,inset+d+1},d/2,c.accent);
        const auto at=symbolAt(inset+p(10),inset+p(10),p(20));
        const auto mark=tile.active?onAccent:tile.kind==ControlTile::Kind::plugin?ink:c.quiet;
        if(tile.symbol){
            const wchar_t text[]{tile.symbol,0};
            ui::label(dc,text,at,pluginIconFont,mark,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
        }else if(tile.bars>=0)ui::signal(dc,at,tile.bars,mark,ui::mix(mark,tile.active?c.accent:c.base,.65));
        else ui::icon(dc,tile.glyph,at,mark);
        const int left=inset+d+p(8),right=left+controlTileText(tile,static_cast<int>(width(r)));
        surfaceText(dc,tile.caption,{left,p(8),right,p(31)},font,ink);
        surfaceText(dc,tile.status,{left,p(30),right,p(52)},smallFont,
            tile.kind==ControlTile::Kind::connection?c.text:c.quiet);
        outline(r,height(r)/2);
        break;
    }
    case ControlTile::Kind::more:{
        const int size=p(12),right=static_cast<int>(width(r))-p(10);
        ui::label(dc,tile.caption,{p(10),0,right-size-p(3),r.bottom},smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
        ui::icon(dc,tile.glyph,symbolAt(right-size,(height(r)-size)/2,size),c.quiet);
        outline(r,height(r)/2);
        break;
    }
    case ControlTile::Kind::action:{
        const int d=p(circle),left=(width(r)-d)/2,size=p(19);
        ui::icon(dc,tile.glyph,symbolAt(left+(d-size)/2,(d-size)/2,size),ink);
        ui::label(dc,tile.caption,{0,p(48),r.right,p(68)},smallFont,c.quiet,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        outline({left,0,left+d,d},d/2);
        break;
    }
    case ControlTile::Kind::settings:case ControlTile::Kind::mute:{
        if(tile.active)ui::card(dc,r,height(r)/2,c.accent);
        const int size=p(18);
        ui::icon(dc,tile.glyph,symbolAt((width(r)-size)/2,(height(r)-size)/2,size),tile.active?onAccent:ink);
        if(tile.active)ui::icon(dc,Glyph::close,symbolAt(width(r)-p(17),height(r)-p(17),p(10)),onAccent);
        outline(r,height(r)/2);
        break;
    }
    case ControlTile::Kind::scene:{
        const RECT pill{p(2),p(2),r.right-p(2),r.bottom-p(2)};
        if(tile.active)ui::card(dc,pill,height(pill)/2,c.accent);
        ui::label(dc,tile.caption,pill,smallFont,tile.active?onAccent:ink,
            DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        outline(pill,height(pill)/2);
        break;
    }
    }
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
    const auto onAccent=lightTheme()?c.card:c.base;
    const int h=height(r);
    // The fill never gets shorter than the circle that holds the icon.
    const int filled=h+MulDiv(std::max(0,width(r)-h),level.value,100);
    if(!level.disabled)ui::card(dc,{0,0,filled+1,h+1},h/2,level.muted?c.quiet:c.accent);
    const int size=p(18);
    ui::icon(dc,level.volume?Glyph::sound:Glyph::brightness,symbolAt((h-size)/2,(h-size)/2,size),
        level.disabled?c.quiet:onAccent);
    const RECT amount{width(r)-p(58),0,width(r)-p(14),h};
    const std::wstring text=level.disabled?L"—":std::to_wstring(level.value)+L"%";
    ui::label(dc,text,amount,font,!level.disabled&&filled>amount.left+width(amount)/2?onAccent:c.text,
        DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
    if(highContrast())ui::card(dc,r,h/2,CLR_INVALID,c.line);
    if(level.focused)ui::card(dc,r,h/2,CLR_INVALID,c.focus);
}

// Over its plates, of the same material as the tracks: the charge fills the mark from the left, green with a bolt
// while charging, and the number stands on it. One text colour reads on the fill and beside it.
void App::drawControlBattery(HDC dc,RECT r,const BatteryStatus& battery) const {
    const auto c=palette();
    const int h=height(r),wide=p(batteryBody),filled=batteryFill(battery.percent,wide);
    if(highContrast()){
        // Below the number: no fill is sure to let system colours be read on it.
        const int saved=SaveDC(dc);
        IntersectClipRect(dc,0,h-p(2),wide,h);
        ui::cardPart(dc,{0,0,wide,h},p(5),filled,c.accent);
        RestoreDC(dc,saved);
        ui::card(dc,{0,0,wide,h},p(5),CLR_INVALID,c.line);
    }else ui::cardPart(dc,{0,0,wide,h},p(5),filled,battery.charging?(lightTheme()?RGB(112,196,162):RGB(38,116,90)):
        ui::mix(c.base,c.text,lightTheme()?.36:.32));
    // Read aloud, it also tells what the colour and the bolt say.
    const auto number=std::to_wstring(battery.percent);
    const auto spoken=L"バッテリー "+number+L"%"+(battery.charging?L"、充電中":battery.plugged?L"、電源接続中":L"");
    const int mark=battery.charging?p(7):0;
    ui::label(dc,ui::LabelLog::current()?spoken:number,{0,0,wide-mark,h},batteryFont,c.text,
        DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
    if(mark)ui::bolt(dc,{wide-p(2)-mark,(h-p(9))/2,wide-p(2),(h-p(9))/2+p(9)},c.text);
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
        move(controlLevelAt(area,GET_X_LPARAM(l)));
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
    if(!plateHover())return;
    POINT cursor{};
    GetCursorPos(&cursor);
    const auto top=WindowFromPoint(cursor);
    HWND next{};
    if(top==dropdown||GetParent(top)==dropdown||dropdownSurface.isInputWindow(top))next=childAt(dropdown,cursor);
    if(next==dropdownHover)return;
    const auto previous=std::exchange(dropdownHover,next);
    syncSurface(dropdown);
    if(previous&&IsWindow(previous))InvalidateRect(previous,nullptr,FALSE);
    if(next)InvalidateRect(next,nullptr,FALSE);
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
        // A card is narrow: what it cuts off is told, the name before what the action does and the
        // line below it, mostly the plugin's own name, under that.
        const int room=controlTileText(controlTile(id),static_cast<int>(width(area)));
        const auto line=quickActionLine(action);
        const bool cut=ui::textWidth(action.label,font)>room;
        first=cut||action.description.empty()?action.label:action.description;
        second=ui::textWidth(line,smallFont)>room?line:!action.message.empty()?action.message:
            cut?action.description:std::wstring{};
    }else if(id>=sceneFirst&&id<sceneFirst+static_cast<int>(sceneOrder.size())){
        const auto mode=sceneOrder[static_cast<size_t>(id-sceneFirst)];
        first=mode==LayoutMode::regular?L"前面のアプリや電源に合わせて切り替えます":
            !cfg.autoScene&&cfg.layoutMode==static_cast<int>(mode)?sceneName(mode)+L"に固定しています":sceneName(mode)+L"に固定します";
        if(mode!=LayoutMode::regular)second=sceneName(LayoutMode::regular)+L"を押すと自動に戻ります";
    }else if(id>=ownSceneFirst&&id<ownSceneFirst+static_cast<int>(cfg.ownScenes.size())){
        const auto& own=cfg.ownScenes[static_cast<size_t>(id-ownSceneFirst)];
        first=own.name;
        second=uiText(L"保存した外観、壁紙、Dock、ウィジェットにします")+(own.at<0?std::wstring{}:L" ("+ownSceneTime(own.at)+L")");
    }else if(id==13||id==controlStore||id==8)first=windowText(dropdownHover);
    else for(const auto& action:controlActions)if(action.id==id)first=action.name;
    if(first.empty())return;
    trayTip.lines={first,second};
    placeTip(trayTip,(area.left+area.right)/2,area.bottom+p(4),p(290));
}
} // namespace dx
