#include "app/app.h"
#include "services/audio_endpoint.h"

namespace dx {
namespace {
std::wstring mediaLength(long long position) {
    const auto seconds=std::max(0LL,position/10000000);
    return std::to_wstring(seconds/60)+L":"+(seconds%60<10?L"0":L"")+std::to_wstring(seconds%60);
}
}

void App::requestRadios() {
    if(!async)return;
    std::thread([state=async,display=monitor]{
        try {
            winrt::init_apartment();
            auto read=readRadioStatus();
            read.brightness=monitorBrightness(display);
            {std::lock_guard lock(state->mutex);state->radio=std::move(read);if(state->owner)PostMessageW(state->owner,radiosReady,0,0);}
            winrt::uninit_apartment();
        } catch (...) {}
    }).detach();
}

int App::listItemHeight(int id) const {
    if(id==detail+40)return 76;
    if(id==detail+41||id==setting+93)return 56;
    if(id==setting+91)return 52;
    if(id==detail+42||id==detail+43)return 43;
    return 34;
}

void App::drawList(const DRAWITEMSTRUCT& item,HWND parent) {
    const auto& c=palette();
    RECT r=item.rcItem;
    const bool selected=(item.itemState&ODS_SELECTED)!=0;
    const auto id=static_cast<int>(item.CtlID);
    const bool search=id==setting+91,notification=id==detail+40,wall=id==detail+41||id==setting+93;
    ui::fill(item.hDC,r,parent==dropdown?(dropdownGlass?paintKey:c.base):
        parent==tool&&toolType==Tool::settings?c.card:c.base);
    if(item.itemID==static_cast<UINT>(-1))return;
    std::wstring name,secondary;
    ui::Glyph glyph=ui::Glyph::folder;
    HICON iconValue=nullptr;
    auto at=static_cast<size_t>(item.itemID);
    if(search&&at<results.size()){
        const auto& row=results[at];name=row.name;
        switch(row.kind){
        case AppKind::application: secondary=L"アプリケーション";glyph=Glyph::apps;break;
        case AppKind::settings: secondary=L"Windows 設定";glyph=Glyph::settings;break;
        case AppKind::file: secondary=L"ファイル";glyph=Glyph::folder;break;
        }
        if(row.kind!=AppKind::settings)iconValue=icon(row.target);
    } else if(notification&&at<visibleNotices.size()){
        const auto& notice=visibleNotices[at];name=notice.app;
        secondary=notice.title;
        glyph=Glyph::bell;
        if(!notice.source.empty())iconValue=icon(L"shell:AppsFolder\\"+notice.source);
        FILETIME utc{static_cast<DWORD>(notice.time),static_cast<DWORD>(static_cast<unsigned long long>(notice.time)>>32)},local{};
        SYSTEMTIME value{};
        if(FileTimeToLocalFileTime(&utc,&local)&&FileTimeToSystemTime(&local,&value)){
            wchar_t time[24]{};swprintf_s(time,L"%02u:%02u",value.wHour,value.wMinute);
            name+=L"   ·   ";name+=time;
        }
    } else if(wall&&at<cfg.gallery.size()){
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
        glyph=id==detail+42?Glyph::sound:id==detail+43?Glyph::apps:Glyph::controls;
        if(id==detail+43&&at<audio.size())iconValue=icon(audio[at].path);
    }
    InflateRect(&r,-p(3),-p(3));
    const bool cardRow=selected||notification||wall||search;
    if(cardRow)ui::card(item.hDC,r,p(11),selected?c.hover:c.card,
       selected?c.focus:notification?c.line:CLR_INVALID);
    const int ix=r.left+p(12),iy=r.top+(height(r)-p(22))/2;
    bool thumb=false;
    if(wall&&thumbs&&at<cfg.gallery.size()){
        thumb=thumbs->draw(item.hDC,{r.left+p(6),r.top+p(5),r.left+p(81),r.bottom-p(5)},cfg.gallery[at]);
    }
    if(thumb){}
    else if(iconValue)DrawIconEx(item.hDC,ix,iy,iconValue,p(22),p(22),0,nullptr,DI_NORMAL);
    else ui::icon(item.hDC,glyph,symbolAt(ix,iy,p(22)),c.accent);
    RECT headingBox{r.left+p(thumb?93:45),r.top,r.right-p(15),r.bottom};
    if(secondary.empty())surfaceText(item.hDC,name,headingBox,font,c.text);
    else {
        headingBox.top+=p(notification?3:4);headingBox.bottom=headingBox.top+p(23);
        surfaceText(item.hDC,name,headingBox,bold,c.text);
        RECT meta{headingBox.left,headingBox.bottom,r.right-p(26),headingBox.bottom+p(17)};
        surfaceText(item.hDC,secondary,meta,smallFont,c.quiet);
        if(notification){
            const auto& notice=visibleNotices[at];
            RECT body{meta.left,meta.bottom,r.right-p(12),r.bottom};
            surfaceText(item.hDC,notice.body,body,smallFont,c.quiet);
        }
    }
    if(search&&selected)ui::icon(item.hDC,Glyph::chevron,symbolAt(r.right-p(26),iy+p(2),p(17)),c.accent);
}

void App::audioChanged(HWND ctrl) {
    if(!ctrl||!IsWindow(ctrl))return;
    const auto value=SendMessageW(ctrl,TBM_GETPOS,0,0);
    if(GetDlgCtrlID(ctrl)==detail+31){
        const float level=static_cast<float>(value)/100;float actual{};bool muted{};
        if(FAILED(defaultVolume(actual,muted,&level)))return;
    }
    if(GetDlgCtrlID(ctrl)==detail+32&&list){
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<audio.size()){
            const float level=static_cast<float>(value)/100;
            if(SUCCEEDED(audio[at].control->SetMasterVolume(level,nullptr)))audio[at].volume=level;
        }
    }
    if(GetDlgCtrlID(ctrl)==detail+33&&async){
        std::thread([state=async,display=monitor,target=static_cast<int>(value)]{
            const auto verified=monitorBrightness(display,target);
            std::lock_guard lock(state->mutex);
            if(verified>=0)state->radio.brightness=verified;
            if(state->owner)PostMessageW(state->owner,radiosReady,1,0);
        }).detach();
    }
    InvalidateRect(dropdown,nullptr,FALSE);
}

void App::drawPanelContent(HDC dc,RECT area) {
    const auto& c=palette();
    auto text=[&](std::wstring_view value,int x,int y,int w,int h,HFONT f,COLORREF tint) {
        surfaceText(dc,value,dropdownContent({p(x),p(y),std::min(area.right-p(12),static_cast<LONG>(p(x+w))),p(y+h)}),f,tint);
    };
    auto section=[&](Glyph mark,std::wstring_view headingText,std::wstring_view description={}) {
        ui::icon(dc,mark,dropdownContent(symbolAt(p(22),p(53),p(20))),c.accent);
        text(headingText,50,47,340,31,heading,c.text);
        if(!description.empty())text(description,22,79,390,25,smallFont,c.quiet);
    };
    if(panel==Panel::control){
        if(controlPage==ControlPage::overview){
            const auto brightness=GetDlgItem(dropdown,detail+33);
            const int outputTop=controlVolumeTop+controlRowStep*(brightness?2:1);
            text(L"コントロール",20,45,290,30,heading,c.text);
            const auto levelRow=[&](int top,Glyph glyph,const wchar_t* label,HWND level){
                ui::card(dc,dropdownContent({p(controlRowLeft),p(top),p(controlRowRight),p(top+controlRowHeight)}),p(12),c.card);
                ui::icon(dc,glyph,dropdownContent(symbolAt(p(36),p(top+14),p(17))),c.quiet);
                text(label,62,top,48,controlRowHeight,font,c.text);
                const auto value=level&&IsWindowEnabled(level)?std::to_wstring(SendMessageW(level,TBM_GETPOS,0,0))+L"%":L"—";
                text(value,113,top,36,controlRowHeight,smallFont,c.quiet);
            };
            levelRow(controlVolumeTop,Glyph::sound,L"音量",slider);
            if(brightness)levelRow(controlVolumeTop+controlRowStep,Glyph::brightness,L"明るさ",brightness);
            ui::card(dc,dropdownContent({p(controlRowLeft),p(outputTop),p(controlRowRight),p(outputTop+121)}),p(12),c.card);
            ui::fill(dc,dropdownContent({p(37),p(outputTop+40),p(392),p(outputTop+40)+1}),c.line);
            ui::fill(dc,dropdownContent({p(37),p(outputTop+80),p(392),p(outputTop+80)+1}),c.line);
            if(!radio.battery.empty()){
                ui::icon(dc,Glyph::battery,dropdownContent(symbolAt(p(23),p(outputTop+129),p(16))),c.quiet);
                text(radio.battery,48,outputTop+124,190,28,smallFont,c.quiet);
            }
        }else{
            const auto caption=controlPage==ControlPage::mixer?L"アプリ別の音量":controlPage==ControlPage::output?L"オーディオ出力":
                controlPage==ControlPage::network?radio.networkName():L"Bluetooth";
            text(caption,69,51,322,31,heading,c.text);
            if(controlPage==ControlPage::mixer&&audio.empty())text(L"現在の出力にアプリ セッションはありません。",24,113,380,32,font,c.quiet);
            if(controlPage==ControlPage::network||controlPage==ControlPage::radio){
                const bool network=controlPage==ControlPage::network;
                ui::card(dc,dropdownContent({p(21),p(105),p(403),p(186)}),p(14),c.card,c.line);
                const auto glyph=network?networkGlyph(radio):Glyph::bluetooth;
                ui::icon(dc,glyph,dropdownContent(symbolAt(p(42),p(128),p(28))),c.accent);
                text(network?radio.networkStatus():radio.bluetooth,86,123,280,39,heading,c.text);
            }
        }
    }
    if(panel==Panel::media){
        const auto& m=snapshot.media;
        text(m.length>0?mediaLength(mediaPosition()):L"—",19,185,46,24,mono,c.quiet);
        text(m.length>0?mediaLength(m.length):L"—",345,185,49,24,mono,c.quiet);
        if(!slider)
            ui::progress(dc,dropdownContent({p(69),p(194),p(332),p(199)}),mediaSliderValue(mediaPosition(),m.length)/10,c,false);
    }
    if(panel==Panel::notice){
        section(Glyph::bell,L"通知センター",snapshot.notificationEnabled&&snapshot.access==1?
            std::to_wstring(history?snapshot.recent.size():snapshot.notices.size())+L" 件":L"通知の表示はオンにしたときに始まります。");
        if(!snapshot.notificationEnabled)text(L"許可した Windows 通知をこのデバイスで表示します。",22,112,410,28,font,c.text);
        else if(snapshot.access!=1)text(L"Windows の通知アクセスを確認してください。",22,112,410,28,font,c.text);
        else if(visibleNotices.empty())text(L"ここに表示する通知はありません。",22,129,420,30,font,c.quiet);
    }
    if(panel==Panel::wallpaper)section(Glyph::wallpaper,L"壁紙",status.empty()?L"最近使った壁紙":status);
    if(panel==Panel::fresh){
        ui::card(dc,{p(12),p(12),p(45),p(45)},p(10),c.card,c.line);
        ui::icon(dc,Glyph::bell,symbolAt(p(20),p(20),p(17)),c.accent);
        text(newest.app,55,9,255,20,smallFont,c.accent);
        text(newest.title,55,29,255,24,bold,c.text);
        text(newest.body,55,54,255,25,font,c.quiet);
    }
}

void App::panelWidgets(bool refresh) {
    const auto rowShown=[&](LRESULT at) {
        RECT item{},view{};
        return GetClientRect(list,&view)&&SendMessageW(list,LB_GETITEMRECT,at,reinterpret_cast<LPARAM>(&item))!=LB_ERR&&
            item.top>=0&&item.top<view.bottom;
    };
    // A refresh of the open notification list reads its state before the controls are destroyed.
    const bool refreshList=refresh&&panel==Panel::notice&&list&&GetDlgCtrlID(list)==detail+40;
    const int focusId=refresh&&GetParent(GetFocus())==dropdown?GetDlgCtrlID(GetFocus()):0;
    std::optional<NoticeKey> selected;
    int top{},selectedRow{-1}; // selectedRow: rows below the top, only while the selection is in view
    if(refreshList){
        top=static_cast<int>(SendMessageW(list,LB_GETTOPINDEX,0,0));
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<visibleNotices.size()){
            selected=NoticeKey{visibleNotices[at].id,visibleNotices[at].time};
            if(rowShown(at))selectedRow=static_cast<int>(at)-top;
        }
    }
    for(auto ctrl:panelChildren)DestroyWindow(ctrl);
    panelChildren.clear();list=nullptr;slider=nullptr;
    dropdownVisual.restingControls.clear();
    dropdownVisual.contentOffset=0;
    const int inset=dropdownInset()?26:0;
    const auto add=[&](const wchar_t* title,int id,int x,int y,int w,int h=34) {
        auto handle=button(dropdown,title,detail+id,x,y-inset,w,h);panelChildren.push_back(handle);return handle;
    };
    const auto selection=[&](int id,int x,int y,int w,int h,const wchar_t* title) {
        list=child(dropdown,L"LISTBOX",title,detail+id,x,y-inset,w,h,WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
        SetWindowSubclass(list,scrollSkin,0,0);
        panelChildren.push_back(list);
        SendMessageW(list,LB_SETITEMHEIGHT,0,p(listItemHeight(detail+id)));
    };
    const auto range=[&](int id,const wchar_t* title,int x,int y,int w,int maximum,int value) {
        auto handle=child(dropdown,TRACKBAR_CLASSW,title,detail+id,x,y-inset,w,31,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(handle,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
        SendMessageW(handle,TBM_SETRANGE,FALSE,MAKELPARAM(0,maximum));SendMessageW(handle,TBM_SETPOS,TRUE,value);
        panelChildren.push_back(handle);
        if(id!=33)slider=handle;
        return handle;
    };
    const auto row=[&](const std::wstring& value){SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(value.c_str()));};
    switch(panel){
    case Panel::tray:
        for(int i=0;i<trayRows;++i)
            if(auto row=add(L"",trayRowFirst+i,0,0,1))SetPropW(row,ui::immediateSurfaceClick,reinterpret_cast<HANDLE>(1));
        add(L"Windows の通知領域を表示",trayNative,0,0,1);
        add(L"前のページ",trayPrev,0,0,1);
        add(L"次のページ",trayNext,0,0,1);
        break;
    case Panel::media:{
        add(L"前の曲",1,126,135,38,38);
        add(L"再生",2,179,130,48,48);
        add(L"次の曲",3,242,135,38,38);
        auto position=range(30,L"再生位置",59,180,283,mediaSliderMax,0);
        SendMessageW(position,TBM_SETLINESIZE,0,mediaSliderMax/100);
        SendMessageW(position,TBM_SETPAGESIZE,0,mediaSliderMax/10);
        add(L"セッション",22,293,138,95,32);
        mediaSecond=-1;
        updateMediaControls();
        updateMediaProgress();
        break;
    }
    case Panel::notice:{
        visibleNotices.clear(); noticeIds.clear();
        shownNoticeMode=noticeMode(snapshot);
        if(shownNoticeMode!=NoticeMode::list){
            add(snapshot.notificationEnabled?L"再接続":L"通知連携を有効にする",4,22,166,221);
            add(L"Windows の通知設定",5,22,214,177);
            add(L"通知アクセスの設定",18,208,214,177);
            break;
        }
        visibleNotices=noticeRows(snapshot,history);
        selection(40,18,105,423,214,L"通知の一覧");
        for(const auto& notice:visibleNotices){row(notice.app+L" "+notice.title);noticeIds.push_back(notice.id);}
        const int at=noticeSelection(visibleNotices,refresh,refreshList,selected);
        SendMessageW(list,LB_SETCURSEL,at,0);
        // The saved scroll position wins, unless other rows pushed a selection that was in view out of it.
        SendMessageW(list,LB_SETTOPINDEX,std::min(top,static_cast<int>(visibleNotices.size())-1),0);
        if(at>=0&&selectedRow>=0&&!rowShown(at))SendMessageW(list,LB_SETTOPINDEX,std::max(0,at-selectedRow),0);
        add(history?L"現在の通知":L"履歴",6,21,329,102);
        EnableWindow(add(history?L"履歴から除く":L"通知を閉じる",7,132,329,138),at>=0);
        EnableWindow(add(history?L"履歴を消去":L"表示分を閉じる",24,278,329,147),!visibleNotices.empty());
        break;
    }
    case Panel::control:{
        auto home=controlPage==ControlPage::overview;
        if(!home)add(L"戻る",25,21,51,37,32);
        if(home){
            float volume{};bool mute{};
            const bool audioAvailable=SUCCEEDED(defaultVolume(volume,mute));
            add(radio.networkName(),10,18,82,192,61);add(L"Bluetooth",11,220,82,192,61);
            auto level=range(31,L"システム音量",controlSliderLeft,controlVolumeTop+6,controlSliderWidth,100,static_cast<int>(std::lround(volume*100)));
            EnableWindow(level,audioAvailable);
            EnableWindow(add(mute?L"消音解除":L"ミュート",8,369,controlVolumeTop+4,36,36),audioAvailable);
            int outputTop=controlVolumeTop+controlRowStep;
            if(radio.brightness>=0){
                range(33,L"ディスプレイの明るさ",controlSliderLeft,outputTop+6,controlSliderWidth,100,radio.brightness);
                outputTop+=controlRowStep;
            }
            add(L"オーディオ出力",9,24,outputTop+3,382,36);
            add(L"アプリ別音量",17,24,outputTop+41,382,36);
            add(L"壁紙",controlWallpaper,24,outputTop+81,382,36);
            add(L"設定",13,375,45,34,31);
        }else if(controlPage==ControlPage::output){
            selection(42,20,100,387,171,L"出力デバイス");
            auto names=outputDevices();size_t first=0;
            while(first<names.size()){
                auto end=names.find(L"\r\n",first);
                row(names.substr(first,end-first));
                if(end==std::wstring::npos)break;
                first=end+2;
            }
            add(L"Windows サウンド設定を開く",19,21,293,232);
        }else if(controlPage==ControlPage::mixer){
            selection(43,20,99,387,145,L"アプリ別オーディオ セッション");
            for(const auto& stream:audio)row(stream.name);
            if(!audio.empty()){
                SendMessageW(list,LB_SETCURSEL,0,0);
                range(32,L"選択したアプリの音量",20,249,288,100,static_cast<int>(std::lround(audio.front().volume*100)));
                add(audio.front().muted?L"消音解除":L"消音",26,316,249,88,31);
            }
            add(L"Windows 音量ミキサー",27,21,298,192);
        }else add(controlPage==ControlPage::network?networkSettingsLabel():L"Windows Bluetooth 設定を開く",19,21,221,243);
        break;
    }
    case Panel::weather:
        add(L"前の時間帯",weatherEarlier,0,0,28,25);add(L"次の時間帯",weatherLater,0,0,28,25);
        add(L"Open-Meteo",21,0,0,89,26);add(L"天気の設定",20,0,0,106,26);break;
    case Panel::calendar:
        add(L"前の月",calendarPrevious,225,14,34,30);
        add(L"次の月",calendarNext,263,14,34,30);
        add(L"今日",calendarToday,217,253,80,30);
        break;
    case Panel::wallpaper:
        add(L"戻る",25,423,38,37,32);
        add(L"追加",14,20,110,113);add(L"ギャラリー",15,143,110,136);add(L"動画停止",16,289,110,142);
        selection(41,18,154,437,140,L"最近使った壁紙");
        for(const auto& path:cfg.gallery)row(filename(path));
        break;
    default:break;
    }
    // A disabled button cannot take the focus back; the list keeps the keyboard inside the panel.
    if(focusId)if(const auto control=GetDlgItem(dropdown,focusId))SetFocus(list&&!IsWindowEnabled(control)?list:control);
}

void App::panelCommand(int id,int event) {
    if(panel==Panel::tray){trayPanelCommand(id,event);return;}
    if(panel==Panel::control&&id==controlWallpaper){setPanel(Panel::wallpaper);return;}
    if(panel==Panel::wallpaper&&id==25){setPanel(Panel::control);return;}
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
    if(id==4&&services){cfg.notificationAccess=true;services->requestNotifications();dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);}
    if(id==5)launchTarget(L"ms-settings:notifications");
    if(id==18)launchTarget(L"ms-settings:privacy-notifications");
    if(id==6){history=!history;panelWidgets();layoutDropdown();}
    if((id==7||id==24)&&services&&list){
        if(id==7){
            const auto now=ticks();
            if(noticeDismissRepeated(noticeDismissedAt,now,GetDoubleClickTime()))return;
            noticeDismissedAt=now;
        }
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        // Closing one row moves to its neighbour first, without scrolling; the refresh then keeps that notice.
        if(id==7&&at>=0){
            const auto top=SendMessageW(list,LB_GETTOPINDEX,0,0);
            SendMessageW(list,LB_SETCURSEL,noticeNeighbour(static_cast<int>(at),static_cast<int>(visibleNotices.size())),0);
            SendMessageW(list,LB_SETTOPINDEX,top,0);
        }
        std::vector<NoticeKey> removed;
        for(size_t i=0;i<visibleNotices.size();++i){
            if(id!=24&&static_cast<LRESULT>(i)!=at)continue;
            if(history)removed.emplace_back(visibleNotices[i].id,visibleNotices[i].time);
            else services->removeNotification(visibleNotices[i].id);
        }
        if(!removed.empty())services->removeFromHistory(removed);
    }
    if(id==8){
        float volume{};bool mute{};
        if(SUCCEEDED(defaultVolume(volume,mute))){
            const bool requested=!mute;
            defaultVolume(volume,mute,nullptr,&requested);
        }
        panelWidgets();layoutDropdown();
    }
    if(id==9||id==10||id==11||id==17||id==25){
        audio.clear();
        controlPage=id==9?ControlPage::output:id==10?ControlPage::network:id==11?ControlPage::radio:id==17?
            ControlPage::mixer:ControlPage::overview;
        if(controlPage==ControlPage::mixer)audio=audioStreams();
        panelWidgets();layoutDropdown();
    }
    if(id==13)showTool(Tool::settings);
    if(id==14)addWallpaper(dropdown);
    if(id==15){page=4;showTool(Tool::settings);}
    if(id==16){cfg.video.clear();startVideo({});refreshWallpaperTint();dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);}
    if(id==19)launchTarget(controlPage==ControlPage::network?(radio.usesEthernet()?L"ms-settings:network-ethernet":L"ms-settings:network-wifi"):controlPage==ControlPage::radio?
        L"ms-settings:bluetooth":L"ms-settings:sound");
    if(id==20){page=8;showTool(Tool::settings);}
    if(id==21)launchTarget(L"https://open-meteo.com/");
    if(id==22&&services){
        const auto menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,1,L"Windows の現在のセッション");
        const auto sources=snapshot.mediaSources;
        for(size_t i=0;i<sources.size();++i)AppendMenuW(menu,MF_STRING,i+2,sources[i].c_str());
        POINT cursor{};GetCursorPos(&cursor);
        const auto item=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,cursor.x,cursor.y,0,dropdown,nullptr);
        DestroyMenu(menu);
        if(item==1)services->selectMedia({});
        else if(item>=2&&static_cast<size_t>(item-2)<sources.size())services->selectMedia(sources[item-2]);
    }
    if(id==41&&event==LBN_DBLCLK&&list){
        auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<cfg.gallery.size())applyWallpaper(std::wstring(cfg.gallery[at]),dropdown);
    }
    if((id==26||id==43)&&list){
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<audio.size()){
            auto& stream=audio[at];
            if(id==26){
                if(SUCCEEDED(stream.control->SetMute(!stream.muted,nullptr)))stream.muted=!stream.muted;
            }
            if(slider)SendMessageW(slider,TBM_SETPOS,TRUE,static_cast<LPARAM>(std::lround(stream.volume*100)));
            SetDlgItemTextW(dropdown,detail+26,stream.muted?L"消音解除":L"消音");
        }
    }
    if(id==27)launchTarget(L"ms-settings:apps-volume");
    if(id==40&&event==LBN_SELCHANGE&&list)
        EnableWindow(GetDlgItem(dropdown,detail+7),SendMessageW(list,LB_GETCURSEL,0,0)>=0);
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
    if(!dropdownGlass)ui::card(dc,area,p(cfg.corner),CLR_INVALID,c.line);
}

void App::drawDropdownContent(HDC dc,RECT area) {
    const auto& c=palette();
    if(panel==Panel::closed)return;
    if(panel==Panel::calendar){drawCalendar(dc,area);return;}
    if(panel==Panel::weather){drawWeather(dc,area);return;}
    if(panel==Panel::tray){drawTrayPanel(dc,area);return;}

    if(panel==Panel::media)drawMediaDetails(dc,area);
    drawPanelContent(dc,area);
    if(panel==Panel::monitor){
        surfaceText(dc,L"システム監視",dropdownContent({p(22),p(54),area.right-p(20),p(81)}),heading,c.text);
        const std::array<std::pair<std::wstring,std::wstring>,3> values{{{L"CPU",pct(metrics.cpu)},
            {L"メモリ",pct(metrics.ram)},{L"GPU 3D",pct(telemetry.gpu)}}};
        for(int i=0;i<3;++i){
            const int x=p(21+i*125);
            ui::card(dc,dropdownContent({x,p(89),x+p(115),p(150)}),p(12),c.card,c.line);
            surfaceText(dc,values[i].first,dropdownContent({x+p(12),p(96),x+p(112),p(114)}),smallFont,c.quiet);
            surfaceText(dc,values[i].second,dropdownContent({x+p(12),p(115),x+p(112),p(141)}),heading,c.text);
        }
        RECT graph=dropdownContent({p(22),p(163),p(396),p(230)});
        ui::card(dc,graph,p(12),c.card,c.line);
        InflateRect(&graph,-p(9),-p(9));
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
        surfaceText(dc,net,dropdownContent({p(22),p(238),area.right-p(20),p(263)}),smallFont,c.quiet);
    }
}

bool App::drawPanelButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    const auto& cardBox=paint.cardBox;
    const auto tint=paint.tint;
    const auto isHover=paint.hover;
    const auto pressed=paint.pressed;
    const auto focused=paint.focused;
    const auto disabled=paint.disabled;
    const int choice=id-detail;
    if(panel==Panel::calendar&&(choice==calendarPrevious||choice==calendarNext)){
        if(isHover||pressed||focused)ui::card(dc,cardBox,p(8),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        paint.centered(choice==calendarPrevious?Glyph::back:Glyph::chevron,p(15),tint);
        return true;
    }
    if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==10||choice==11)){
        const bool network=choice==10;
        const auto& detailText=network?radio.networkStatus():radio.bluetooth;
        const bool active=detailText==L"接続済み"||detailText==L"オン";
        ui::card(dc,cardBox,p(12),isHover||pressed?c.hover:c.card,focused?c.focus:CLR_INVALID);
        ui::card(dc,{p(12),p(13),p(50),p(51)},p(19),active?ui::mix(c.raised,c.accent,.25):c.raised);
        const auto glyph=network?networkGlyph(radio):Glyph::bluetooth;
        ui::icon(dc,glyph,symbolAt(p(21),p(22),p(20)),active?c.accent:c.quiet);
        surfaceText(dc,caption,{p(62),p(9),r.right-p(12),p(33)},bold,tint);
        surfaceText(dc,detailText,{p(62),p(34),r.right-p(12),p(55)},smallFont,c.quiet);
        return true;
    }
    if(panel==Panel::media&&choice<=3){
        if(choice==2||pressed||focused||isHover)
            ui::card(dc,cardBox,p(choice==2?24:20),choice==2?(disabled?c.card:pressed?ui::mix(c.accent,c.text,.14):c.accent):
                pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        paint.centered(choice==1?Glyph::previous:choice==3?Glyph::next:snapshot.media.playing?Glyph::pause:Glyph::play,p(22),
            choice==2&&!disabled?(lightTheme()?c.card:c.base):tint);return true;
    }
    if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==8||choice==13)){
        ui::card(dc,cardBox,p(18),isHover||pressed?c.hover:c.raised,focused?c.focus:CLR_INVALID);
        paint.centered(choice==8?Glyph::sound:Glyph::settings,p(17),tint);return true;
    }
    if(choice==25){
        ui::card(dc,cardBox,p(10),isHover||pressed?c.hover:c.card,focused?c.focus:c.line);
        paint.centered(Glyph::back,p(19),tint);return true;
    }
    if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==9||choice==17||choice==controlWallpaper)){
        if(pressed||focused)ui::card(dc,cardBox,p(7),pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        const auto glyph=choice==9?Glyph::sound:choice==17?Glyph::controls:Glyph::wallpaper;
        ui::icon(dc,glyph,symbolAt(p(12),p(10),p(17)),c.quiet);
        surfaceText(dc,caption,{p(38),0,r.right-p(34),r.bottom},font,tint);
        ui::icon(dc,Glyph::chevron,symbolAt(r.right-p(26),p(10),p(15)),c.quiet);return true;
    }
    return false;
}
} // namespace dx
