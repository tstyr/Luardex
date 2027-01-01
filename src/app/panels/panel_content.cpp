#include "app/app.h"
#include "core/background.h"
#include "core/worker_apartment.h"
#include "services/audio_endpoint.h"
#include "services/media_source.h"

namespace dx {
namespace {
std::wstring mediaLength(long long position) {
    const auto seconds=std::max(0LL,position/10000000);
    return std::to_wstring(seconds/60)+L":"+(seconds%60<10?L"0":L"")+std::to_wstring(seconds%60);
}
}

void App::requestRadios() {
    if(!async)return;
    radio.battery=readBattery(); // At once, for the panel that is about to be built.
    {
        std::lock_guard lock(async->mutex);
        async->radioMonitor=monitor;
        if(!async->radioReads.ask())return; // The reading under way goes round again.
    }
    const auto failed=[](AsyncSurface& state){
        {std::lock_guard lock(state.mutex);state.radioReads.fail();}
        log(L"Radio status unavailable");
    };
    if(!runInBackground(L"radios",[state=async,failed]{
        try {
            const WorkerApartment apartment;
            for(bool more=true;more;){
                HMONITOR display{};
                {std::lock_guard lock(state->mutex);display=state->radioMonitor;}
                auto read=readRadioStatus();
                read.brightness=monitorBrightness(display);
                std::lock_guard lock(state->mutex);
                state->radio=std::move(read);
                if(state->owner)PostMessageW(state->owner,radiosReady,0,0);
                more=state->radioReads.done();
            }
        } catch (...) {failed(*state);}
    }))failed(*async);
}

int App::listItemHeight(int id) const {
    if(id==setting+93)return 56;
    if(id==setting+91)return launcher::searchRowHeight;
    return 34;
}

void App::drawList(const DRAWITEMSTRUCT& item,HWND parent) {
    const auto& c=palette();
    RECT r=item.rcItem;
    const bool selected=(item.itemState&ODS_SELECTED)!=0;
    const auto id=static_cast<int>(item.CtlID);
    const bool wall=id==setting+93,order=id==setting+92;
    ui::fill(item.hDC,r,parent==dropdown?(dropdownGlass?paintKey:c.base):
        parent==tool&&toolType==Tool::settings?c.card:c.base);
    if(item.itemID==static_cast<UINT>(-1))return;
    std::wstring name,secondary;
    ui::Glyph glyph=ui::Glyph::folder;
    auto at=static_cast<size_t>(item.itemID);
    if(wall&&at<cfg.gallery.size()){
        const auto& path=cfg.gallery[at];name=filename(path);
        secondary=isVideo(path)?L"動画":L"静止画";glyph=isVideo(path)?Glyph::play:Glyph::wallpaper;
        if(thumbs)thumbs->request(path);
        if(path==cfg.video||path==cfg.image)secondary+=L"  ·  使用中";
    } else {
        const auto length=SendMessageW(item.hwndItem,LB_GETTEXTLEN,item.itemID,0);
        if(length>=0&&length<=32768){
            name.resize(static_cast<size_t>(length)+1);
            SendMessageW(item.hwndItem,LB_GETTEXT,item.itemID,reinterpret_cast<LPARAM>(name.data()));
            name.resize(static_cast<size_t>(length));
        }
        // The list of the modules of the top bar shows each with the sign that it has there.
        const auto module=std::find(modules.begin(),modules.end(),name);
        glyph=module==modules.end()?Glyph::controls:moduleGlyphs[static_cast<size_t>(module-modules.begin())];
    }
    InflateRect(&r,-p(3),-p(3));
    const bool cardRow=selected||wall;
    if(cardRow&&order)ui::card(item.hDC,r,p(ui::rowRadius),highContrast()?c.hover:settingsInset(c.card,1.3),
        highContrast()||(item.itemState&ODS_FOCUS)?c.focus:CLR_INVALID);
    else if(cardRow)ui::card(item.hDC,r,p(ui::groupRadius),selected?c.hover:c.card,selected?c.focus:CLR_INVALID);
    const int ix=r.left+p(12),iy=r.top+(height(r)-p(22))/2;
    bool thumb=false;
    if(wall&&thumbs&&at<cfg.gallery.size()){
        thumb=thumbs->draw(item.hDC,{r.left+p(6),r.top+p(5),r.left+p(81),r.bottom-p(5)},cfg.gallery[at]);
    }
    if(thumb){}
    else if(order)ui::icon(item.hDC,glyph,symbolAt(r.left+p(10),iy+p(2),p(18)),c.text);
    else ui::icon(item.hDC,glyph,symbolAt(ix,iy,p(22)),c.accent);
    RECT headingBox{r.left+p(thumb?93:order?38:45),r.top,r.right-p(15),r.bottom};
    if(secondary.empty())surfaceText(item.hDC,name,headingBox,font,c.text);
    else {
        headingBox.top+=p(4);headingBox.bottom=headingBox.top+p(23);
        surfaceText(item.hDC,name,headingBox,bold,c.text);
        RECT meta{headingBox.left,headingBox.bottom,r.right-p(26),headingBox.bottom+p(17)};
        surfaceText(item.hDC,secondary,meta,smallFont,c.quiet);
    }
}

void App::audioChanged(HWND ctrl) {
    if(!ctrl||!IsWindow(ctrl))return;
    const auto value=SendMessageW(ctrl,TBM_GETPOS,0,0);
    if(GetDlgCtrlID(ctrl)==detail+31){
        const float level=static_cast<float>(value)/100;float actual{};bool muted{};
        if(FAILED(defaultVolume(actual,muted,&level)))return;
    }
    if(GetDlgCtrlID(ctrl)==detail+33&&async){
        // A display takes a moment for each value, and the wheel asks for many: one thread writes them in order.
        bool start{};
        {
            std::lock_guard lock(async->mutex);
            async->brightnessMonitor=monitor;
            start=async->brightnessWrites.ask(static_cast<int>(value));
        }
        const auto failed=[](AsyncSurface& state){
            {std::lock_guard lock(state.mutex);state.brightnessWrites.fail();}
            log(L"Brightness could not be set");
        };
        if(start&&!runInBackground(L"brightness",[state=async,failed]{
            try {
                for(;;){
                    HMONITOR display{};
                    std::optional<int> target;
                    {
                        std::lock_guard lock(state->mutex);
                        target=state->brightnessWrites.take();
                        display=state->brightnessMonitor;
                    }
                    if(!target)return;
                    auto verified=monitorBrightness(display,*target);
                    if(verified<0)verified=monitorBrightness(display);
                    std::lock_guard lock(state->mutex);
                    if(state->brightnessWrites.waiting())continue; // An older value would pull the slider back.
                    if(verified>=0)state->radio.brightness=verified;
                    if(state->owner)PostMessageW(state->owner,radiosReady,1,0);
                }
            } catch (...) {failed(*state);}
        }))failed(*async);
    }
    // The overview shows each value inside its slider, which repaints itself.
    if(!controlOverview())InvalidateRect(dropdown,nullptr,FALSE);
}

void App::drawPanelTitle(HDC dc,std::wstring_view title,int right,bool below) const {
    surfaceText(dc,uiText(title),{p(below?54:ui::panelInset),p(12),right,p(43)},plainHeading,palette().text);
}

void App::drawPanelLink(HDC dc,const RECT& box,std::wstring_view caption,bool hot,bool focused) const {
    const auto c=palette();
    if(hot||focused)ui::card(dc,box,p(ui::rowRadius),hot?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
    surfaceText(dc,caption,{box.left+p(6),box.top,box.right-p(20),box.bottom},smallFont,c.quiet);
    ui::icon(dc,Glyph::chevron,symbolAt(box.right-p(18),(box.top+box.bottom-p(12))/2,p(12)),c.quiet);
}

int App::panelLinkWidth(std::wstring_view caption) const {return ui::textWidth(caption,smallFont)+p(36);}

std::array<RECT,4> App::monitorCards(int width) const {
    const int left=p(ui::panelInset),room=width-2*left,gap=p(ui::space::s);
    std::array<RECT,4> cards{};
    for(int i=0;i<3;++i)cards[static_cast<size_t>(i)]=
        dropdownContent({left+i*(room+gap)/3,p(80),left+(i+1)*(room+gap)/3-gap,p(144)});
    cards[3]=dropdownContent({left,p(152),left+room,p(226)});
    return cards;
}

std::vector<ui::Plate> App::monitorPlates() const {
    std::vector<ui::Plate> plates;
    if(highContrast())return plates;
    for(const auto& card:monitorCards(static_cast<int>(width(dropdownVisual.bounds)))){
        auto plate=controlPlate({0,0,1,1},cardCorner(),ControlVeil::group);
        plate.area=card;
        plates.push_back(plate);
    }
    return plates;
}

void App::drawPanelContent(HDC dc,RECT area) {
    const auto& c=palette();
    auto text=[&](std::wstring_view value,int x,int y,int w,int h,HFONT f,COLORREF tint) {
        surfaceText(dc,value,dropdownContent({p(x),p(y),std::min(area.right-p(12),static_cast<LONG>(p(x+w))),p(y+h)}),f,tint);
    };
    if(panel==Panel::control){
        if(controlPage==ControlPage::overview){
            drawControlCenter(dc,area);
        }else{
            const auto caption=controlPage==ControlPage::mixer?L"アプリ別の音量":controlPage==ControlPage::output?L"オーディオ出力":
                controlPage==ControlPage::plugins?L"プラグインの操作":activityPage()?L"作業":controlPage==ControlPage::network?radio.networkName():L"Bluetooth";
            drawPanelTitle(dc,caption,area.right-p(ui::panelInset),true);
        }
    }
    if(panel==Panel::media){
        const auto& m=snapshot.media;
        // The times end at the edges of the panel, so that the bar lies in its middle. Three digits of minutes fit.
        const auto total=m.length>0?mediaLength(m.length):std::wstring(L"—");
        const int edge=406-ui::panelInset,wide=std::min(52,MulDiv(ui::textWidth(total,mono),1000,std::max(1,p(1000)))+1);
        text(m.length>0?mediaLength(mediaPosition()):L"—",ui::panelInset,mediaTimelineTop+5,54,24,mono,c.quiet);
        text(total,edge-wide,mediaTimelineTop+5,wide+2,24,mono,c.quiet);
        if(!slider)
            ui::progress(dc,dropdownContent({p(80),p(mediaTimelineTop+14),p(330),p(mediaTimelineTop+19)}),
                mediaSliderValue(mediaPosition(),m.length)/10,c,false);
    }
    if(panel==Panel::notice){
        drawPanelTitle(dc,L"通知センター",area.right-p(20));
        if(shownNoticeMode!=NoticeMode::list){
            text(L"通知の表示はオンにしたときに始まります。",ui::panelInset,70,390,24,smallFont,c.quiet);
            text(snapshot.notificationEnabled?L"Windows の通知アクセスを確認してください。":L"許可した Windows 通知をこのデバイスで表示します。",
                ui::panelInset,104,390,28,font,c.text);
        }
    }
    if(panel==Panel::wallpaper){
        drawWallpaperPanel(dc,area);
    }
    if(panel==Panel::fresh){
        if(awayUi.card)drawWelcome(dc);
        else drawNoticeBanner(dc);
        if(bannerArrival.sequence&&!ui::LabelLog::current()){
            // First paint of this arrival. Numbers only: notification text is never logged.
            const auto paintMs=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-bannerArrival.posted).count();
            const auto total=bannerArrival.beforePaintMs+paintMs;
            noticeLatency.add(total);
            const auto stats=noticeLatency.summary();
            log(L"Notice latency ms: path="+std::wstring(bannerArrival.byId?L"id":L"list")+L" wait="+std::to_wstring(bannerArrival.waitMs)+L" fetch="+std::to_wstring(bannerArrival.fetchMs)+
                L" paint="+std::to_wstring(paintMs)+L" total="+std::to_wstring(total)+
                L" windows="+std::to_wstring(bannerArrival.windowsMs)+L"; last "+std::to_wstring(stats.count)+
                L" median="+std::to_wstring(stats.median)+L" p95="+std::to_wstring(stats.p95)+L" max="+std::to_wstring(stats.max));
            bannerArrival={};
        }
    }
}

void App::panelWidgets(bool refresh) {
    const int focusId=refresh&&GetParent(GetFocus())==dropdown?GetDlgCtrlID(GetFocus()):0;
    for(auto ctrl:panelChildren)DestroyWindow(ctrl);
    panelChildren.clear();slider=nullptr;
    dropdownVisual.restingControls.clear();
    dropdownVisual.contentOffset=0;
    if(!mixerPage())closeMixer();
    if(!networkPage()&&!controlOverview())wifi.close();
    if(!outputPage())outputs.close();
    if(!bluetoothPage())bluetooth.close();
    KillTimer(bar,controlTipTimer);
    // What the tooltip named may be gone. One of an icon on the bar stays: the pointer is still on it.
    if(!trayUi.hoverTarget)hideTip(trayTip);
    const int inset=dropdownInset()?26:0;
    const auto add=[&](const wchar_t* title,int id,int x,int y,int w,int h=34) {
        auto handle=button(dropdown,title,detail+id,x,y-inset,w,h);panelChildren.push_back(handle);return handle;
    };
    const auto range=[&](int id,const wchar_t* title,int x,int y,int w,int maximum,int value) {
        auto handle=child(dropdown,TRACKBAR_CLASSW,title,detail+id,x,y-inset,w,31,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(handle,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
        nameControl(handle,title);
        SendMessageW(handle,TBM_SETRANGE,FALSE,MAKELPARAM(0,maximum));SendMessageW(handle,TBM_SETPOS,TRUE,value);
        panelChildren.push_back(handle);
        if(id!=33)slider=handle;
        return handle;
    };
    switch(panel){
    case Panel::plugin:pluginPanelWidgets();break;
    case Panel::fresh:welcomeWidgets();break;
    case Panel::tray:
        for(int i=0;i<trayRows;++i)
            if(auto row=add(L"",trayRowFirst+i,0,0,1))SetPropW(row,ui::immediateSurfaceClick,reinterpret_cast<HANDLE>(1));
        add(L"Windows の通知領域を表示",trayNative,0,0,1);
        add(L"前のページ",trayPrev,0,0,1);
        add(L"次のページ",trayNext,0,0,1);
        break;
    case Panel::media:{
        add(L"",mediaOpenSource,12,12,382,94);
        add(L"前の曲",1,126,111,38,38);
        add(L"再生",2,179,106,48,48);
        add(L"次の曲",3,242,111,38,38);
        auto position=range(30,L"再生位置",71,mediaTimelineTop,268,mediaSliderMax,0);
        SendMessageW(position,TBM_SETLINESIZE,0,mediaSliderMax/100);
        SendMessageW(position,TBM_SETPAGESIZE,0,mediaSliderMax/10);
        add(L"再生元のアプリを選択",mediaSourceButton,350,111,38,38);
        mediaUi.second=-1;
        updateMediaControls();
        updateMediaProgress();
        break;
    }
    case Panel::notice:{
        visibleNotices.clear();
        shownNoticeMode=noticeMode(snapshot);
        if(shownNoticeMode!=NoticeMode::list){
            // The step that is needed takes the whole width; the two ways into Windows share the line below.
            add(snapshot.notificationEnabled?L"再接続":L"通知連携を有効にする",4,18,144,394,36);
            add(L"Windows の通知設定",5,18,184,195,36);
            add(L"通知アクセスの設定",18,217,184,195,36);
            break;
        }
        add(L"現在の通知",noticeNow,0,0,1);
        add(L"履歴",noticePast,0,0,1);
        add(L"Windows の通知設定",5,0,0,1);
        add(L"",noticeCloseAll,0,0,1);
        noticeWidgets();
        break;
    }
    case Panel::control:{
        auto home=controlPage==ControlPage::overview;
        if(!home)add(L"戻る",25,14,38,32,32);
        if(home){
            controlCenterWidgets();
        }else if(controlPage==ControlPage::output){
            outputWidgets();
            const auto* link=L"Windows のサウンド設定を開く";
            add(link,19,12,298,MulDiv(ui::textWidth(link,smallFont),1000,p(1000))+36,32);
            outputsChanged();
        }else if(controlPage==ControlPage::mixer){
            mixerWidgets();
            const auto* link=L"Windows の音量ミキサーを開く";
            add(link,mixerLink,12,298,MulDiv(ui::textWidth(link,smallFont),1000,p(1000))+36,32);
        }else if(quickActionPage()){
            listWidgets(L"プラグインの操作");
            const auto* link=L"プラグインの設定を開く";
            add(link,19,12,298,MulDiv(ui::textWidth(link,smallFont),1000,p(1000))+36,32);
            quickActionsChanged();
        }else if(activityPage()){
            listWidgets(L"作業");
            const auto* clear=L"終わった作業を消す";
            add(clear,listRefresh,320,298,MulDiv(ui::textWidth(clear,smallFont),1000,p(1000))+20,32);
            showActivities();
        }else if(networkPage()){
            networkWidgets();
            const auto wide=[&](const wchar_t* text,int room){return MulDiv(ui::textWidth(text,smallFont),1000,p(1000))+room;};
            add(networkSettingsLabel(),19,12,298,wide(L"Windows イーサネット設定を開く",36),32); // The kind of network may turn out later.
            add(L"再検索",listRefresh,320,298,wide(L"検索しています…",20),32);
            networkChanged();
        }else{
            bluetoothWidgets();
            const auto wide=[&](const wchar_t* text,int room){return MulDiv(ui::textWidth(text,smallFont),1000,p(1000))+room;};
            add(L"Windows Bluetooth 設定を開く",19,12,298,wide(L"Windows Bluetooth 設定を開く",36),32);
            add(L"機器を追加",listRefresh,320,298,wide(L"探すのをやめる",20),32);
            bluetoothChanged();
        }
        break;
    }
    case Panel::weather:
        add(L"前の時間帯",weatherEarlier,0,0,28,25);add(L"次の時間帯",weatherLater,0,0,28,25);
        add(L"Open-Meteo",21,0,0,89,26);add(L"天気の設定",20,0,0,106,26);break;
    case Panel::calendar:
        // The last ones end 20 before the edge, without the 2 around what is drawn.
        add(L"前の月",calendarPrevious,232,12,32,32);
        add(L"次の月",calendarNext,266,12,32,32);
        add(L"今日",calendarToday,218,251,80,34);
        break;
    case Panel::wallpaper:
        add(L"戻る",25,14,38,32,32);
        wallpaperWidgets();
        break;
    default:break;
    }
    // Without its control the focus stays inside the panel.
    if(focusId){
        const auto control=GetDlgItem(dropdown,focusId);
        SetFocus(control&&IsWindowEnabled(control)&&IsWindowVisible(control)?control:dropdown);
    }
}

void App::panelCommand(int id,int event) {
    if(panel==Panel::tray){trayPanelCommand(id,event);return;}
    if(panel==Panel::plugin){pluginPanelCommand(id,event);return;}
    if(panel==Panel::control&&id==controlWallpaper){setPanel(Panel::wallpaper);return;}
    if(panel==Panel::wallpaper&&id==25){setPanel(Panel::control);return;}
    if((id<40||buttonPressed(event))&&wallpaperCommand(id))return; // From 40 on every notice of a control arrives here.
    if(panel==Panel::weather&&(id==weatherEarlier||id==weatherLater)){
        scrollWeatherHours(id==weatherEarlier?-1:1);
        return;
    }
    if(panel==Panel::calendar){
        if(id==calendarPrevious)changeCalendarMonth(-1);
        if(id==calendarNext)changeCalendarMonth(1);
        if(id==calendarToday)changeCalendarMonth(0);
        return;
    }
    if(id>=1&&id<=3&&services)services->transport(id==1?2:id==2?1:3);
    if(id==4&&services){cfg.notificationAccess=true;services->requestNotifications();settingsChanged();}
    if(id==5)launchTarget(L"ms-settings:notifications");
    if(id==18)launchTarget(L"ms-settings:privacy-notifications");
    if((id==noticeNow||id==noticePast)&&buttonPressed(event)&&history!=(id==noticePast)){
        history=id==noticePast;
        noticePane.cells.clear();noticePane.hover=-1;noticePane.scroll=0; // Another list, from its top.
        showNotices();
        // Layout alone may not repaint the tab whose selection just changed.
        for(const int tab:{noticeNow,noticePast})
            if(const auto button=GetDlgItem(dropdown,detail+tab))InvalidateRect(button,nullptr,FALSE);
    }
    if(id==noticeCloseAll&&noticePane.window){
        std::vector<size_t> all(visibleNotices.size());
        for(size_t i=0;i<all.size();++i)all[i]=i;
        dismissNotices(all);
    }
    if(id==8){
        float volume{};bool mute{};
        if(SUCCEEDED(defaultVolume(volume,mute))){
            const bool requested=!mute;
            defaultVolume(volume,mute,nullptr,&requested);
        }
        followVolume();
    }
    if(id==9||id==10||id==11||id==17||id==25)
        turnControlPage(id==9?ControlPage::output:id==10?ControlPage::network:id==11?ControlPage::radio:id==17?
            ControlPage::mixer:ControlPage::overview);
    if(controlOverview()&&buttonPressed(event)){
        if(id>=pluginTileFirst&&id<pluginTilesAll)pressPluginTile(id-pluginTileFirst);
        else if(id==pluginTilesAll)turnControlPage(ControlPage::plugins);
        else if(id>=sceneFirst&&id<sceneFirst+static_cast<int>(sceneOrder.size()))
            chooseScene(sceneOrder[static_cast<size_t>(id-sceneFirst)]);
        else if(id>=ownSceneFirst&&id<ownSceneFirst+static_cast<int>(cfg.ownScenes.size()))chooseOwnScene(static_cast<size_t>(id-ownSceneFirst));
    }
    if(id==13)showTool(Tool::settings);
    if(id==controlStore)showPluginStore();
    // As in Windows' quick settings, the panel makes way for the page it opens.
    if((id==controlFocus&&launchTarget(L"ms-settings:quiethours"))||
        (id==controlDisplay&&launchTarget(L"ms-settings:display")))setPanel(Panel::closed);
    if(id==14)addWallpaper(dropdown);
    if(id==15){page=4;showTool(Tool::settings);}
    if((id==welcomeNotices||id==welcomeTasks)&&buttonPressed(event)){welcomePressed(id);return;}
    if(id==listRefresh&&buttonPressed(event)){
        // From 40 on every notice of a control arrives here.
        if(networkPage())wifi.scan();
        else if(activityPage())clearEndedActivities();
        else if(bluetoothPage())bluetooth.search(!bluetooth.snapshot()->searching);
    }
    if(id==19&&quickActionPage()){page=pluginsPage;showTool(Tool::settings);}
    else if(id==19)launchTarget(controlPage==ControlPage::network?(radio.usesEthernet()?L"ms-settings:network-ethernet":L"ms-settings:network-wifi"):controlPage==ControlPage::radio?
        L"ms-settings:bluetooth":L"ms-settings:sound");
    if(id==20){page=8;showTool(Tool::settings);}
    if(id==21)launchTarget(L"https://open-meteo.com/");
    if(id==mediaOpenSource&&showMediaSource(snapshot.media.app,snapshot.media.title)){setPanel(Panel::closed);return;}
    if(id==mediaSourceButton&&services){
        const auto menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,1,L"自動（Windows が選ぶアプリ）");
        const auto sources=snapshot.mediaSources;
        for(size_t i=0;i<sources.size();++i){
            auto name=mediaAppName(sources[i]);
            for(size_t at=0;(at=name.find(L'&',at))!=std::wstring::npos;at+=2)name.insert(at,1,L'&'); // not a mnemonic
            AppendMenuW(menu,MF_STRING,i+2,name.c_str());
        }
        POINT cursor{};GetCursorPos(&cursor);
        const auto item=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,cursor.x,cursor.y,0,dropdown,nullptr);
        DestroyMenu(menu);
        if(item==1)services->selectMedia({});
        else if(item>=2&&static_cast<size_t>(item-2)<sources.size())services->selectMedia(sources[item-2]);
    }
    if(id==mixerLink)launchTarget(L"ms-settings:apps-volume");
}

void App::drawDropdown(HDC dc,RECT area,int contentOffset) {
    const auto& c=palette();
    const auto background=dropdownGlass?paintKey:c.base;
    ui::fill(dc,area,background);
    drawDropdownContent(dc,area);
    if(contentOffset>0&&contentOffset<height(area)&&
        BitBlt(dc,0,contentOffset,width(area),height(area)-contentOffset,dc,0,0,SRCCOPY)){
        ui::fill(dc,{0,0,area.right,contentOffset},background);
    }
    if(!dropdownGlass)ui::card(dc,area,p(panelCorner()),CLR_INVALID,c.line);
}

void App::drawDropdownContent(HDC dc,RECT area) {
    const auto& c=palette();
    if(panel==Panel::closed)return;
    if(panel==Panel::calendar){drawCalendar(dc,area);return;}
    if(panel==Panel::weather){drawWeather(dc,area);return;}
    if(panel==Panel::tray){drawTrayPanel(dc,area);return;}
    if(panel==Panel::plugin){drawPluginPanel(dc,area);if(!dropdownGlass)ui::card(dc,area,p(panelCorner()),CLR_INVALID,palette().line);return;}

    drawPanelContent(dc,area);
    if(panel==Panel::monitor){
        drawPanelTitle(dc,L"システム監視",area.right-p(20));
        const std::array<std::pair<std::wstring,std::wstring>,3> values{{{L"CPU",pct(metrics.cpu)},
            {L"メモリ",pct(metrics.ram)},{L"GPU 3D",pct(telemetry.gpu)}}};
        const auto cards=monitorCards(static_cast<int>(width(area)));
        // On glass they are plates in the material (monitorPlates).
        if(!dropdownGlass||highContrast())
            for(const auto& card:cards)ui::card(dc,card,p(cardCorner()),c.card,c.line);
        for(size_t i=0;i<3;++i){
            const auto& card=cards[i];
            const int x=card.left+p(ui::space::m),end=card.right-p(ui::space::s);
            surfaceText(dc,values[i].first,{x,card.top+p(8),end,card.top+p(26)},smallFont,c.quiet);
            surfaceText(dc,values[i].second,{x,card.top+p(27),end,card.top+p(55)},heading,c.text);
        }
        RECT graph=cards[3];
        InflateRect(&graph,-p(ui::space::m),-p(ui::space::m));
        if(metrics.history.size()>1){
            auto pen=CreatePen(PS_SOLID,p(2),c.accent);auto old=SelectObject(dc,pen);
            int i=0;
            for(auto value:metrics.history){
                int x=graph.left+(width(graph)-1)*i/static_cast<int>(metrics.history.size()-1);
                int y=graph.bottom-(height(graph)-1)*value/100;
                if(i++==0)MoveToEx(dc,x,y,nullptr);else LineTo(dc,x,y);
            }
            SelectObject(dc,old);DeleteObject(pen);
        }
        auto net=telemetry.networkAvailable?L"受信 "+std::to_wstring(static_cast<int>(telemetry.received/1024))+L" / 送信 "+
            std::to_wstring(static_cast<int>(telemetry.sent/1024))+L" KiB/s":L"通信速度  —";
        surfaceText(dc,net,dropdownContent({p(ui::panelInset),p(236),area.right-p(ui::panelInset),p(260)}),smallFont,c.quiet);
    }
}

bool App::drawPanelButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& cardBox=paint.cardBox;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const auto disabled=paint.disabled;
    const int choice=id-detail;
    if(panel==Panel::calendar&&(choice==calendarPrevious||choice==calendarNext)){
        if(isHover||pressed||focused)ui::card(dc,cardBox,static_cast<int>(height(cardBox))/2,isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        paint.centered(choice==calendarPrevious?Glyph::back:Glyph::chevron,p(15),tint);
        return true;
    }
    if(panel==Panel::media&&choice==mediaOpenSource){drawMediaDetails(dc,paint.rect,focused);return true;}
    if(panel==Panel::media&&(choice<=3||choice==mediaSourceButton)){
        if(choice==2||pressed||focused||isHover)
            ui::card(dc,cardBox,p(choice==2?24:20),choice==2?(disabled?c.card:pressed?ui::mix(c.accent,c.text,.14):c.accent):
                pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        paint.centered(choice==1?Glyph::previous:choice==3?Glyph::next:choice==mediaSourceButton?Glyph::apps:
            snapshot.media.playing?Glyph::pause:Glyph::play,p(22),
            choice==2&&!disabled?(lightTheme()?c.card:c.base):tint);return true;
    }
    if(drawWallpaperButton(paint))return true;
    if(choice==25){
        ui::card(dc,cardBox,static_cast<int>(height(cardBox))/2,chipColor(isHover||pressed),
            focused?c.focus:chipEdge());
        paint.centered(Glyph::back,p(16),tint);return true;
    }
    if(panel==Panel::notice&&choice==4){
        // The one thing to do on this page.
        const auto ink=lightTheme()?c.card:c.base;
        ui::card(dc,cardBox,p(ui::rowRadius),disabled?c.card:isHover||pressed?ui::mix(c.accent,c.text,.14):c.accent,focused?c.focus:CLR_INVALID);
        ui::label(dc,paint.caption,cardBox,font,disabled?c.quiet:ink,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        return true;
    }
    if(noticePane.window&&(choice==noticeNow||choice==noticePast)){
        const bool chosen=history==(choice==noticePast),hot=isHover||pressed;
        if(chosen||hot||focused)ui::card(dc,cardBox,p(ui::rowRadius),chosen?chipColor(hot):hot?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        ui::label(dc,choice==noticeNow?L"現在":L"履歴",cardBox,font,chosen?c.text:c.quiet,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
        return true;
    }
    if((listPage()&&choice==19)||(mixerPage()&&choice==mixerLink)||(noticePane.window&&choice==5)){
        drawPanelLink(dc,cardBox,paint.caption,isHover||pressed,focused);
        return true;
    }
    if((listPage()&&choice==listRefresh)||(noticePane.window&&choice==noticeCloseAll)){
        if(isHover||pressed||focused)ui::card(dc,cardBox,p(ui::rowRadius),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        ui::label(dc,paint.caption,{cardBox.left+p(6),cardBox.top,cardBox.right-p(6),cardBox.bottom},smallFont,
            disabled?c.quiet:c.accent,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_RIGHT);
        return true;
    }
    return false;
}
} // namespace dx
