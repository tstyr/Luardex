#include "app/app.h"
#include "core/background.h"
#include "core/worker_apartment.h"
#include <type_traits>

namespace dx {
namespace {
constexpr wchar_t paneClass[]=L"DesktopExtension.WallpaperPane";
constexpr wchar_t paneProp[]=L"DesktopExtension.WallpaperPaneState";
constexpr UINT_PTR settleTimer=1;
// DIPs. From the top: the title, the current wallpaper, the tabs, the pictures and the line with the link.
// The pictures keep to the edges of the title; the scroll bar lies beside them, in the margin.
constexpr int panelWidth=430,side=ui::panelInset,previewTop=54,previewWide=208,previewHigh=117,tabTop=183,tabHigh=32,
    gridTop=225,gridBottom=50,barRoom=12,gap=8,emptyHeight=92,corner=ui::controlRadius;
constexpr std::array<const wchar_t*,3> tabNames{L"履歴",L"ギャラリー",L"お気に入り"};
constexpr COLORREF onPicture=RGB(255,255,255),badge=RGB(24,26,31);
constexpr BYTE veil=138;
constexpr DWORD wallpaperSettleMs=250;

// A view of the scroll bar's thumb within its track.
struct Thumb { int top{},height{}; };
Thumb thumbAt(int scroll,int content,int view,int least) {
    if(content<=view||view<=0)return {};
    const int size=std::clamp(MulDiv(view,view,content),std::min(least,view),view);
    return {MulDiv(view-size,scroll,content-view),size};
}
int clampScroll(int to,int content,int view) {return std::clamp(to,0,std::max(0,content-view));}

// Empty for a plain colour, and nothing when Windows did not answer.
std::optional<std::wstring> pictureOn(const RECT& area) {
    ComPtr<IDesktopWallpaper> desktop;
    UINT count{};
    std::optional<std::wstring> path;
    if(FAILED(CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop)))||
        FAILED(desktop->GetMonitorDevicePathCount(&count)))return path;
    for(UINT i=0;i<count&&(!path||path->empty());++i){
        PWSTR device{},found{};
        RECT rect{};
        const auto result=desktop->GetMonitorDevicePathAt(i,&device);
        using ShellString=std::unique_ptr<wchar_t,decltype(&CoTaskMemFree)>;
        const ShellString devicePath(device,CoTaskMemFree);
        if(FAILED(result)||!device||!*device||desktop->GetMonitorRECT(device,&rect)!=S_OK||!EqualRect(&rect,&area))
            continue;
        const auto read=desktop->GetWallpaper(device,&found);
        const ShellString wallpaper(found,CoTaskMemFree);
        if(SUCCEEDED(read))path=found?found:L"";
    }
    return path;
}
}

const std::wstring& App::wallpaperShown() const {
    return wallpaperInUse(cfg.video,wallpaperNow,wallpaperTold,cfg.image);
}

bool App::wallpaperUsed(const std::wstring& path) const {
    return wallpaperSettled(path,wallpaperShown(),isVideo(path),wallpaper&&wallpaper->active());
}

const std::vector<std::wstring>& App::wallpaperList() const {
    return wallTab==WallpaperTab::history?cfg.wallpaperHistory:wallTab==WallpaperTab::gallery?cfg.gallery:cfg.favorites;
}

// Asks Windows which picture it shows, now and after every change while the page is open: other programs set it as well,
// and a change through IDesktopWallpaper is told to nobody. The answers come with wallpaperFound.
void App::watchWallpaper() {
    MONITORINFO info{sizeof(info)};
    if(!GetMonitorInfoW(monitor,&info))return;
    const std::shared_ptr<void> stop(CreateEventW(nullptr,TRUE,FALSE,nullptr),[](HANDLE event){if(event)CloseHandle(event);});
    if(!stop)return;
    auto updates=std::make_shared<WallpaperUpdates>();
    wallPane.updates=updates;
    wallPane.stopWatch=stop;
    if(!runInBackground(L"wallpaper watch",[owner=bar,area=info.rcMonitor,stop,updates]{
        try{
            const WorkerApartment apartment;
            const winrt::handle changed{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
            HKEY key{};
            if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Control Panel\\Desktop",0,KEY_NOTIFY,&key)!=ERROR_SUCCESS)key=nullptr;
            const std::unique_ptr<std::remove_pointer_t<HKEY>,decltype(&RegCloseKey)> watched(key,RegCloseKey);
            while(WaitForSingleObject(stop.get(),0)==WAIT_TIMEOUT){
                // Ask before the query, so that nothing falls between them.
                const bool heard=changed&&key&&
                    RegNotifyChangeKeyValue(key,FALSE,REG_NOTIFY_CHANGE_LAST_SET,changed.get(),TRUE)==ERROR_SUCCESS;
                if(auto picture=pictureOn(area);
                    picture&&!updates->publish(std::move(*picture),[owner]{return PostMessageW(owner,wallpaperFound,0,0);}))break;
                if(!heard){log(L"Wallpaper changes are not followed");break;}
                const HANDLE either[]{stop.get(),changed.get()};
                if(WaitForMultipleObjects(2,either,FALSE,INFINITE)!=WAIT_OBJECT_0+1)break;
                if(WaitForSingleObject(stop.get(),wallpaperSettleMs)!=WAIT_TIMEOUT)break;
            }
        }catch(...){log(L"Wallpaper query failed");}
    })){
        wallPane.updates.reset();
        wallPane.stopWatch.reset();
        log(L"Wallpaper changes are not followed");
    }
}

void App::wallpaperChanged(std::wstring path) {
    const bool first=!std::exchange(wallpaperTold,true);
    if(samePath(path,wallpaperNow)&&!(first&&path.empty()))return;
    wallpaperNow=std::move(path);
    showWallpaper();
}

int App::wallpaperPaneHeight() const {
    const int most=std::max(p(110),static_cast<int>(height(screen.rcWork))*7/10-p(gridTop+gridBottom));
    return std::min(wallPane.content>0?wallPane.content:p(emptyHeight),most);
}

SIZE App::wallpaperPanelSize() const {
    // layoutDropdown() scales this and takes the inset off.
    return {panelWidth,gridTop+MulDiv(wallpaperPaneHeight(),1000,std::max(1,p(1000)))+1+gridBottom+26};
}

void App::wallpaperWidgets() {
    static bool ready=false;
    if(!ready){
        WNDCLASSW type{};
        type.hInstance=instance();type.lpszClassName=paneClass;type.lpfnWndProc=wallpaperPaneProc;
        type.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&type)){log(L"Wallpaper class unavailable "+errorHex(HRESULT_FROM_WIN32(GetLastError())));return;}
        ready=true;
    }
    const auto wide=[&](const wchar_t* text,HFONT face,int room){return MulDiv(ui::textWidth(text,face),1000,p(1000))+room;};
    const auto add=[&](const wchar_t* title,int id,int x,int y,int w,int h){
        const auto control=button(dropdown,title,detail+id,x,y,w,h);
        panelChildren.push_back(control);
        return control;
    };
    add(L"動画を停止",16,side+previewWide+14,previewTop+previewHigh-30,wide(L"動画を停止",smallFont,30),32);
    int x=side;
    for(size_t i=0;i<tabNames.size();++i){
        const int room=wide(tabNames[i],font,24);
        add(tabNames[i],wallpaperTabFirst+static_cast<int>(i),x,tabTop,room,tabHigh);
        x+=room+2;
    }
    const int plus=wide(L"追加",font,39);
    add(L"追加",14,panelWidth-side+ui::rowInset-plus,tabTop,plus,tabHigh); // Its text ends at the edge, not its plate.
    auto& pane=wallPane;
    pane={};
    pane.window=CreateWindowExW(WS_EX_CONTROLPARENT,paneClass,L"壁紙の一覧",WS_CHILD|WS_VISIBLE,
        p(side),p(gridTop),p(panelWidth-2*side+barRoom),wallpaperPaneHeight(),dropdown,nullptr,instance(),this);
    if(!pane.window){log(L"Wallpaper list could not be created");return;}
    SetPropW(pane.window,paneProp,&pane);
    // The backing window behind the clear pixels looks for the control under the pointer in here.
    SetPropW(pane.window,inputContainer,reinterpret_cast<HANDLE>(1));
    SetPropW(pane.window,ui::surfaceWheelControl,reinterpret_cast<HANDLE>(1));
    panelChildren.push_back(pane.window);
    const auto inner=[&](const wchar_t* type,DWORD style){
        const auto control=child(pane.window,type,L"",0,0,0,1,1,style,false);
        if(control)SetWindowSubclass(control,wallpaperPaneSkin,0,reinterpret_cast<DWORD_PTR>(this));
        return control;
    };
    pane.bar=inner(TRACKBAR_CLASSW,TBS_VERT|TBS_NOTICKS);
    // Not in the order of Tab, as they move with the pointer; the keyboard has Delete, F and the menu.
    pane.star=inner(L"BUTTON",BS_OWNERDRAW|BS_NOTIFY);
    pane.remove=inner(L"BUTTON",BS_OWNERDRAW|BS_NOTIFY);
    if(pane.bar)SetWindowTextW(pane.bar,L"スクロール");
    add(L"壁紙の設定",15,side-ui::rowInset,0,wide(L"壁紙の設定",smallFont,36),32);
    if(thumbs){
        thumbs->setTile({wallpaperGrid().tileWidth(),wallpaperGrid().tileHeight()});
        thumbs->retry();
    }
    if(!std::exchange(wallpaperNoteWaits,false))wallpaperNote.clear();
    refreshWallpapers(false);
    showWallpaper();
    watchWallpaper();
}

void App::closeWallpapers(const WallpaperPane& pane) {
    if(pane.updates)pane.updates->close();
    if(pane.stopWatch)SetEvent(pane.stopWatch.get());
    // The gallery of the settings draws from the same pictures.
    if(thumbs&&!(tool&&toolType==Tool::settings&&page==4))thumbs->release();
}

// settled: what is on screen stays where it is.
void App::refreshWallpapers(bool settled) {
    auto& pane=wallPane;
    if(!pane.window)return;
    pane.items=settled?settledOrder(pane.items,wallpaperList()):wallpaperList();
    const bool focused=IsChild(pane.window,GetFocus())!=FALSE;
    while(pane.tiles.size()>pane.items.size()){
        const auto last=pane.tiles.back();
        if(GetFocus()==last&&pane.tiles.size()>1)SetFocus(pane.tiles[pane.tiles.size()-2]);
        pane.tiles.pop_back();
        DestroyWindow(last);
    }
    while(pane.tiles.size()<pane.items.size()){
        const auto tile=child(pane.window,L"BUTTON",L"",0,0,0,1,1,BS_OWNERDRAW|BS_NOTIFY|WS_TABSTOP,false);
        if(!tile){pane.items.resize(pane.tiles.size());log(L"Wallpaper tile could not be created");break;}
        SetWindowSubclass(tile,wallpaperPaneSkin,0,reinterpret_cast<DWORD_PTR>(this));
        SetWindowPos(tile,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
        pane.tiles.push_back(tile);
    }
    if(focused&&!IsChild(pane.window,GetFocus()))SetFocus(dropdown);
    pane.content=wallpaperGrid().content(static_cast<int>(pane.items.size()));
    pane.hover=-1;
    for(size_t i=0;i<tabNames.size();++i)if(const auto tab=GetDlgItem(dropdown,detail+wallpaperTabFirst+static_cast<int>(i))){
        const auto caption=std::wstring(tabNames[i])+(i==static_cast<size_t>(wallTab)?L"（表示中）":L"");
        if(windowText(tab)!=caption){SetWindowTextW(tab,caption.c_str());InvalidateRect(tab,nullptr,FALSE);}
    }
    nameWallpapers();
    layoutDropdown(); // Places the pane.
    layoutWallpapers();
    updateWallpaperHover();
    InvalidateRect(pane.window,nullptr,FALSE);
}

// What a screen reader says of the tiles.
void App::nameWallpapers() {
    for(size_t i=0;i<wallPane.items.size();++i){
        const auto& path=wallPane.items[i];
        const auto caption=filename(path)+(isVideo(path)?L"、動画":L"、静止画")+(wallpaperUsed(path)?L"、使用中":L"")+
            (holdsPath(cfg.favorites,path)?L"、お気に入り":L"");
        if(windowText(wallPane.tiles[i])!=caption)SetWindowTextW(wallPane.tiles[i],caption.c_str());
    }
}

// The upper part follows the wallpaper in use, and with it the mark in the grid.
void App::showWallpaper() {
    if(panel!=Panel::wallpaper||!wallPane.window)return;
    if(const auto toggle=GetDlgItem(dropdown,detail+16)){
        const bool playing=!cfg.video.empty();
        const auto* caption=playing?L"動画を停止":L"動画を再開";
        if(windowText(toggle)!=caption){SetWindowTextW(toggle,caption);InvalidateRect(toggle,nullptr,FALSE);}
        const bool wanted=playing||!stoppedVideo.empty();
        if(!wanted&&GetFocus()==toggle)SetFocus(dropdown);
        ShowWindow(toggle,wanted?SW_SHOWNA:SW_HIDE);
    }
    nameWallpapers();
    InvalidateRect(dropdown,nullptr,FALSE);
    InvalidateRect(wallPane.window,nullptr,FALSE);
}

void App::layoutWallpaperPanel(int w,int h) {
    if(!wallPane.window)return;
    SetWindowPos(wallPane.window,nullptr,p(side),p(gridTop),w-2*p(side)+p(barRoom),std::max(p(40),h-p(gridTop+gridBottom)),
        SWP_NOACTIVATE|SWP_NOZORDER);
    if(const auto link=GetDlgItem(dropdown,detail+15))
        SetWindowPos(link,nullptr,p(side-ui::rowInset),h-p(42),0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER);
}

TileGrid App::wallpaperGrid() const {
    return {p(panelWidth-2*side),3,p(gap)};
}

RECT App::wallpaperTile(size_t at) const {
    auto area=wallpaperGrid().tile(static_cast<int>(at));
    OffsetRect(&area,0,-wallPane.scroll);
    return area;
}

// The tile that shows its name and commands: the one under the pointer, else the one the keyboard is on.
int App::activeWallpaper() const {
    const auto& pane=wallPane;
    if(pane.hover>=0)return pane.hover;
    const auto focus=GetFocus();
    const auto at=std::find(pane.tiles.begin(),pane.tiles.end(),focus);
    return at!=pane.tiles.end()&&!(SendMessageW(focus,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)?static_cast<int>(at-pane.tiles.begin()):-1;
}

void App::layoutWallpapers() {
    auto& pane=wallPane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    const int view=static_cast<int>(height(client));
    pane.scroll=clampScroll(pane.scroll,pane.content,view);
    const auto place=[&](HWND control,const RECT& box,bool shown){
        SetWindowPos(control,nullptr,box.left,box.top,static_cast<int>(width(box)),static_cast<int>(height(box)),
            SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS|SWP_NOREDRAW|(shown?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    };
    // A tile outside the view stays in the order of Tab, which scrolls to it.
    for(size_t i=0;i<pane.tiles.size();++i)place(pane.tiles[i],wallpaperTile(i),true);
    if(pane.bar)place(pane.bar,{client.right-p(barRoom),0,client.right,view},pane.content>view);
    placeWallpaperCommands();
}

RECT App::wallpaperCommandArea(size_t at,bool star) const {
    const auto tile=wallpaperTile(at);
    const int size=p(24),right=tile.right-p(4)-(star&&wallTab!=WallpaperTab::favorites?size+p(2):0);
    return {right-size,tile.top+p(4),right,tile.top+p(4)+size};
}

void App::placeWallpaperCommands() {
    auto& pane=wallPane;
    const bool shown=pane.hover>=0&&pane.hover<static_cast<int>(pane.items.size());
    for(const bool star:{true,false}){
        const auto control=star?pane.star:pane.remove;
        if(!control)continue;
        if(!shown||(!star&&wallTab==WallpaperTab::favorites)){ShowWindow(control,SW_HIDE);continue;}
        const auto at=static_cast<size_t>(pane.hover);
        const auto* caption=star?(holdsPath(cfg.favorites,pane.items[at])?L"お気に入りから外す":L"お気に入りに追加"):
            wallTab==WallpaperTab::history?L"履歴から削除":L"ギャラリーから外す";
        if(windowText(control)!=caption)SetWindowTextW(control,caption);
        const auto box=wallpaperCommandArea(at,star);
        SetWindowPos(control,HWND_TOP,box.left,box.top,static_cast<int>(width(box)),static_cast<int>(height(box)),
            SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW|SWP_SHOWWINDOW);
    }
}

void App::scrollWallpapers(int to) {
    auto& pane=wallPane;
    if(!pane.window)return;
    RECT client{};
    GetClientRect(pane.window,&client);
    to=clampScroll(to,pane.content,static_cast<int>(height(client)));
    if(to==pane.scroll)return;
    UpdateWindow(pane.window); // What waits to be drawn is still meant for the old place.
    const int moved=pane.scroll-to;
    pane.scroll=to;
    layoutWallpapers();
    // What stays in sight is moved and only the rest is drawn. The smooth corners were mixed for the colours a
    // little further up or down, so the grid is drawn afresh once it rests.
    const RECT tiles{0,0,client.right-p(barRoom),client.bottom},edge{client.right-p(barRoom),0,client.right,client.bottom};
    ScrollWindowEx(pane.window,0,moved,&tiles,&tiles,nullptr,nullptr,SW_INVALIDATE);
    InvalidateRect(pane.window,&edge,FALSE);
    SetTimer(pane.window,settleTimer,150,nullptr);
    updateWallpaperHover();
}

// The pointer may be over drawn pixels, a button or the backing window, so the tile follows its position.
void App::updateWallpaperHover() {
    auto& pane=wallPane;
    if(!pane.window)return;
    POINT at{};
    GetCursorPos(&at);
    const auto top=WindowFromPoint(at);
    int next=-1;
    if(!pane.barDragging&&(top==pane.window||GetParent(top)==pane.window||dropdownSurface.isInputWindow(top))){
        RECT client{};
        GetClientRect(pane.window,&client);
        ScreenToClient(pane.window,&at);
        if(PtInRect(&client,at))for(size_t i=0;i<pane.items.size();++i){
            const auto tile=wallpaperTile(i);
            if(PtInRect(&tile,at)){next=static_cast<int>(i);break;}
        }
    }
    hoverWallpaper(next);
}

void App::hoverWallpaper(int next) {
    auto& pane=wallPane;
    if(next==pane.hover)return;
    const int before=activeWallpaper();
    pane.hover=next;
    placeWallpaperCommands();
    for(const int at:{before,activeWallpaper()})if(at>=0&&at<static_cast<int>(pane.items.size())){
        const auto tile=wallpaperTile(static_cast<size_t>(at));
        InvalidateRect(pane.window,&tile,FALSE);
    }
}

void App::saveWallpapers() {
    settingsChanged();
    // The settings may show the same lists.
    if(tool&&toolType==Tool::settings&&page==4)buildTool();
}

void App::useWallpaper(size_t at) {
    if(at>=wallPane.items.size())return;
    const auto path=wallPane.items[at];
    if(wallpaperUsed(path))return;
    if(thumbs&&thumbs->look(path)==Thumbnails::Look::missing){
        wallpaperNote=L"元のファイルが見つからないため、適用できません";
        showWallpaper();
        return;
    }
    applyWallpaper(path,dropdown);
}

void App::toggleFavorite(size_t at) {
    if(at>=wallPane.items.size())return;
    const auto path=wallPane.items[at];
    wallpaperNote.clear();
    if(!dropPath(cfg.favorites,path)){
        if(cfg.favorites.size()>=wallpaperGalleryMost)wallpaperNote=L"お気に入りは "+std::to_wstring(wallpaperGalleryMost)+L" 件までです";
        else {cfg.favorites.push_back(path);keepInGallery(cfg.gallery,cfg.favorites,path,false);}
    }
    saveWallpapers();
    refreshWallpapers(true);
    showWallpaper();
}

// Takes it out of the list. The file itself is never touched.
void App::forgetWallpaper(size_t at) {
    if(at>=wallPane.items.size())return;
    const auto path=wallPane.items[at];
    if(wallTab==WallpaperTab::history)dropPath(cfg.wallpaperHistory,path);
    else {
        dropPath(cfg.favorites,path);
        if(wallTab==WallpaperTab::gallery)dropPath(cfg.gallery,path);
    }
    wallpaperNote.clear();
    saveWallpapers();
    refreshWallpapers(true);
    showWallpaper();
}

void App::stopVideo() {
    videoTrial.end();
    wallpaperNote.clear();
    if(!cfg.video.empty())stoppedVideo=cfg.video;
    cfg.video.clear();
    startVideo({});
    refreshWallpaperTint();
    settingsChanged();
    showWallpaper();
}

bool App::wallpaperCommand(int id) {
    if(panel!=Panel::wallpaper)return false;
    if(id>=wallpaperTabFirst&&id<wallpaperTabFirst+static_cast<int>(tabNames.size())){
        const auto next=static_cast<WallpaperTab>(id-wallpaperTabFirst);
        if(next!=wallTab){wallTab=next;wallPane.scroll=0;refreshWallpapers(false);}
        return true;
    }
    if(id!=16)return false;
    if(!cfg.video.empty())stopVideo();
    else if(!stoppedVideo.empty())applyWallpaper(std::wstring(stoppedVideo),dropdown);
    return true;
}

void App::wallpaperMenu(size_t at,POINT where) {
    if(at>=wallPane.items.size())return;
    const auto path=wallPane.items[at];
    const auto menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING|(wallpaperUsed(path)?MF_GRAYED:0),1,L"壁紙にする\tEnter");
    AppendMenuW(menu,MF_STRING,2,holdsPath(cfg.favorites,path)?L"お気に入りから外す\tF":L"お気に入りに追加\tF");
    if(wallTab!=WallpaperTab::favorites)
        AppendMenuW(menu,MF_STRING,3,wallTab==WallpaperTab::history?L"履歴から削除\tDelete":L"ギャラリーから外す\tDelete");
    const auto choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,where.x,where.y,0,dropdown,nullptr);
    DestroyMenu(menu);
    // The list may have changed behind the menu.
    const auto found=std::find(wallPane.items.begin(),wallPane.items.end(),path);
    if(!choice||found==wallPane.items.end())return;
    at=static_cast<size_t>(found-wallPane.items.begin());
    if(choice==1)useWallpaper(at);
    else if(choice==2)toggleFavorite(at);
    else forgetWallpaper(at);
}

bool App::wallpaperKey(const MSG& msg) {
    auto& pane=wallPane;
    if(!pane.window||msg.message!=WM_KEYDOWN||GetParent(msg.hwnd)!=pane.window)return false;
    const auto found=std::find(pane.tiles.begin(),pane.tiles.end(),msg.hwnd);
    if(found==pane.tiles.end())return false;
    const int at=static_cast<int>(found-pane.tiles.begin()),count=static_cast<int>(pane.tiles.size());
    const bool repeated=(msg.lParam&(1LL<<30))!=0;
    switch(msg.wParam){
    case VK_LEFT:case VK_RIGHT:case VK_UP:case VK_DOWN:case VK_HOME:case VK_END:
        SetFocus(pane.tiles[static_cast<size_t>(tileStep(at,count,msg.wParam,wallpaperGrid().columns))]);
        break;
    // IsDialogMessage would send Enter to the default command of the panel.
    case VK_RETURN:if(!repeated)useWallpaper(static_cast<size_t>(at));return true;
    case VK_DELETE:if(!repeated)forgetWallpaper(static_cast<size_t>(at));break;
    case 'F':if(GetKeyState(VK_CONTROL)<0||GetKeyState(VK_MENU)<0)return false;if(!repeated)toggleFavorite(static_cast<size_t>(at));break;
    default:return false;
    }
    SendMessageW(dropdown,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);
    return true;
}

void App::drawWallpaperPanel(HDC dc,RECT area) {
    const auto& c=palette();
    drawPanelTitle(dc,L"壁紙",area.right-p(ui::panelInset),true);
    const auto& shown=wallpaperShown();
    const RECT at{p(side),p(previewTop),p(side+previewWide),p(previewTop+previewHigh)};
    const auto look=shown.empty()||!thumbs?Thumbnails::Look::none:thumbs->look(shown,true);
    if(look==Thumbnails::Look::waiting)thumbs->request(shown,true);
    paintOnDropdown(dc,at,at,[&](HDC out,RECT r){
        if(look==Thumbnails::Look::ready&&thumbs->drawRound(out,r,shown,p(ui::groupRadius),0,true))return;
        ui::card(out,r,p(ui::groupRadius),c.card,CLR_INVALID);
        ui::icon(out,isVideo(shown)?Glyph::play:Glyph::wallpaper,symbolAt((width(r)-p(24))/2,(height(r)-p(24))/2,p(24)),c.quiet);
    });
    const int left=p(side+previewWide+14),right=area.right-p(side);
    const auto line=[&](std::wstring_view text,int top,int high,HFONT face,COLORREF tint,UINT flags){
        const RECT box{left,p(top),right,p(top+high)};
        paintOnDropdown(dc,box,box,[&](HDC out,RECT r){ui::label(out,text,r,face,tint,flags);});
    };
    constexpr UINT single=DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
    line(L"現在の壁紙",previewTop,18,smallFont,c.quiet,single);
    line(shown.empty()?L"設定されていません":filename(shown),previewTop+20,24,font,c.text,single);
    if(!wallpaperNote.empty()){line(wallpaperNote,previewTop+46,38,smallFont,c.text,DT_WORDBREAK);return;}
    if(!shown.empty())line(look==Thumbnails::Look::missing?L"元のファイルが見つかりません":!cfg.video.empty()?std::wstring_view(status):L"静止画",
        previewTop+46,18,smallFont,c.quiet,single);
}

bool App::drawWallpaperButton(const ButtonPaint& paint) {
    if(panel!=Panel::wallpaper)return false;
    const auto& c=paint.colors;
    const auto& box=paint.cardBox;
    const int choice=paint.id-detail;
    const bool hot=paint.hover||paint.pressed;
    const auto chip=chipColor();
    const auto shape=[&](COLORREF rest){
        if(hot||paint.focused||rest!=CLR_INVALID)ui::card(paint.dc,box,p(ui::rowRadius),!hot?rest:rest==c.hover?c.raised:c.hover,paint.focused?c.focus:CLR_INVALID);
    };
    constexpr UINT line=DT_SINGLELINE|DT_VCENTER|DT_NOCLIP;
    if(choice>=wallpaperTabFirst&&choice<wallpaperTabFirst+static_cast<int>(tabNames.size())){
        const bool chosen=choice-wallpaperTabFirst==static_cast<int>(wallTab);
        shape(chosen?chip:CLR_INVALID);
        ui::label(paint.dc,tabNames[static_cast<size_t>(choice-wallpaperTabFirst)],box,font,chosen?c.text:c.quiet,line|DT_CENTER);
        return true;
    }
    if(choice==14){
        shape(CLR_INVALID);
        ui::icon(paint.dc,Glyph::plus,symbolAt(box.left+p(9),(box.top+box.bottom-p(16))/2,p(16)),c.accent);
        ui::label(paint.dc,paint.caption,{box.left+p(29),box.top,box.right,box.bottom},font,c.accent,line);
        return true;
    }
    if(choice==15){
        drawPanelLink(paint.dc,box,paint.caption,hot,paint.focused);
        return true;
    }
    if(choice==16){
        shape(chip);
        ui::label(paint.dc,paint.caption,box,smallFont,c.text,line|DT_CENTER);
        return true;
    }
    return false;
}

// r starts at the origin and lies over the colours behind the tile.
void App::drawWallpaperTile(HDC dc,RECT r,size_t at) {
    const auto c=palette();
    const auto& path=wallPane.items[at];
    const bool active=static_cast<int>(at)==activeWallpaper(),used=wallpaperUsed(path),moving=isVideo(path);
    const auto look=thumbs?thumbs->look(path):Thumbnails::Look::none;
    if(look==Thumbnails::Look::waiting&&thumbs)thumbs->request(path);
    const bool picture=look==Thumbnails::Look::ready&&thumbs->drawRound(dc,r,path,p(corner),active?veil:BYTE{0});
    const auto ink=picture?onPicture:c.text;
    if(!picture){
        ui::card(dc,r,p(corner),active?c.hover:c.card,CLR_INVALID);
        if(look==Thumbnails::Look::missing&&!active)
            ui::label(dc,L"ファイルなし",r,smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        else if(look!=Thumbnails::Look::missing)
            ui::icon(dc,moving?Glyph::play:Glyph::wallpaper,symbolAt((width(r)-p(20))/2,(height(r)-p(20))/2,p(20)),c.quiet);
    }
    const auto disc=[&](int x,int y,Glyph glyph,COLORREF back,COLORREF front){
        ui::card(dc,{x,y,x+p(20),y+p(20)},p(10),back,CLR_INVALID);
        ui::icon(dc,glyph,symbolAt(x+p(4),y+p(4),p(12)),front);
    };
    if(moving&&picture)disc(r.left+p(6),r.top+p(6),Glyph::play,badge,onPicture);
    if(active){
        ui::label(dc,look==Thumbnails::Look::missing?L"ファイルなし · "+filename(path):filename(path),
            {r.left+p(8),r.bottom-p(24),r.right-p(used?30:8),r.bottom-p(4)},smallFont,ink,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
    }
    const bool favorite=holdsPath(cfg.favorites,path);
    if(static_cast<int>(at)==wallPane.hover){
        POINT pointer{};
        GetCursorPos(&pointer);ScreenToClient(wallPane.window,&pointer);
        const auto origin=wallpaperTile(at);
        for(const bool star:{true,false}){
            if(!star&&wallTab==WallpaperTab::favorites)continue;
            auto box=wallpaperCommandArea(at,star);
            const bool hot=PtInRect(&box,pointer)!=FALSE;
            OffsetRect(&box,-origin.left,-origin.top);
            if(hot)ui::card(dc,box,p(7),picture?badge:c.raised,CLR_INVALID);
            if(star)ui::label(dc,favorite?L"★":L"☆",box,font,ink,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
            else ui::icon(dc,Glyph::close,symbolAt(box.left+p(6),box.top+p(6),p(12)),ink);
        }
    }else if(favorite){
        const RECT box{r.right-p(26),r.top+p(6),r.right-p(6),r.top+p(26)};
        ui::card(dc,box,p(10),badge,CLR_INVALID);
        ui::label(dc,L"★",box,smallFont,onPicture,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOCLIP);
    }
    if(used)disc(r.right-p(26),r.bottom-p(26),Glyph::check,c.accent,lightTheme()?c.card:c.base);
    const auto tile=wallPane.tiles[at];
    if(GetFocus()==tile&&!(SendMessageW(tile,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS))
        for(int i=0;i<p(2);++i){RECT edge=r;InflateRect(&edge,-i,-i);ui::card(dc,edge,p(corner)-i,CLR_INVALID,c.focus);}
}

void App::paintWallpapers(HDC dc) {
    auto& pane=wallPane;
    RECT client{};
    GetClientRect(pane.window,&client);
    const auto draw=[&](const RECT& area,const std::function<void(HDC,RECT)>& paint){
        RECT surface=area;
        if(!RectVisible(dc,&area))return; // Asks for the exact region: after scrolling it is an edge and the bar.
        MapWindowPoints(pane.window,dropdown,reinterpret_cast<POINT*>(&surface),2);
        paintOnDropdown(dc,area,surface,paint);
        ExcludeClipRect(dc,area.left,area.top,area.right,area.bottom);
    };
    const int saved=SaveDC(dc);
    if(pane.content>height(client))draw({client.right-p(barRoom),0,client.right,client.bottom},[&](HDC out,RECT r){
        const auto thumb=thumbAt(pane.scroll,pane.content,static_cast<int>(height(r)),p(28));
        const int wide=p(pane.barDragging?6:4);
        ui::card(out,{r.right-p(2)-wide,thumb.top,r.right-p(2),thumb.top+thumb.height},wide/2,
            ui::mix(palette().quiet,palette().base,pane.barDragging?0:.35));
    });
    for(size_t i=0;i<pane.items.size();++i){
        const auto tile=wallpaperTile(i);
        if(tile.bottom>0&&tile.top<client.bottom)draw(tile,[&](HDC out,RECT r){drawWallpaperTile(out,r,i);});
    }
    if(pane.items.empty())draw(client,[&](HDC out,RECT r){
        const auto* words=wallTab==WallpaperTab::history?L"使った壁紙がここに並びます":wallTab==WallpaperTab::gallery?
            L"「追加」から画像や動画を登録できます":L"壁紙の ☆ を押すと、ここに並びます";
        ui::label(out,words,{r.left,r.top,r.right-p(barRoom),r.bottom},font,palette().quiet,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
    });
    ui::fill(dc,client,dropdownGlass?paintKey:palette().base);
    RestoreDC(dc,saved);
}

LRESULT CALLBACK App::wallpaperPaneProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE)
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
    auto* self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    auto* pane=static_cast<WallpaperPane*>(GetPropW(hwnd,paneProp));
    if(!self||!pane)return DefWindowProcW(hwnd,msg,w,l);
    switch(msg){
    case WM_GETOBJECT:return self->answerAutomation(hwnd,w,l).value_or(0);
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        const auto dc=BeginPaint(hwnd,&ps);
        self->paintWallpapers(dc);
        EndPaint(hwnd,&ps);
        return 0;
    }
    case WM_PRINTCLIENT:self->paintWallpapers(reinterpret_cast<HDC>(w));return 0;
    case WM_SIZE:self->layoutWallpapers();return 0;
    case WM_DRAWITEM:return TRUE; // The tile is drawn as a whole.
    case WM_MOUSEMOVE:{
        TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&tracking);
        self->updateWallpaperHover();
        return 0;
    }
    case WM_MOUSELEAVE:self->updateWallpaperHover();return 0;
    case WM_MOUSEWHEEL:
        if(!pane->barDragging)self->scrollWallpapers(pane->scroll-MulDiv(GET_WHEEL_DELTA_WPARAM(w),
            self->wallpaperGrid().tileHeight()+self->p(gap),WHEEL_DELTA));
        return 0;
    case WM_TIMER:
        KillTimer(hwnd,w);
        InvalidateRect(hwnd,nullptr,FALSE);
        return 0;
    case WM_CONTEXTMENU:{
        const auto from=reinterpret_cast<HWND>(w);
        int at=pane->hover;
        POINT where{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if(l==-1){ // From the keyboard.
            const auto found=std::find(pane->tiles.begin(),pane->tiles.end(),from);
            if(found==pane->tiles.end())return 0;
            at=static_cast<int>(found-pane->tiles.begin());
            const auto tile=self->wallpaperTile(static_cast<size_t>(at));
            where={tile.left+self->p(12),tile.bottom-self->p(12)};
            ClientToScreen(hwnd,&where);
        }
        if(at>=0)self->wallpaperMenu(static_cast<size_t>(at),where);
        return 0;
    }
    case WM_COMMAND:{
        // One press is one command: the second of a double click is none for the star and the cross.
        const auto from=reinterpret_cast<HWND>(l);
        if(!from||HIWORD(w)!=BN_CLICKED)return 0;
        const auto found=std::find(pane->tiles.begin(),pane->tiles.end(),from);
        if(found!=pane->tiles.end())self->useWallpaper(static_cast<size_t>(found-pane->tiles.begin()));
        else if(pane->hover>=0&&from==pane->star)self->toggleFavorite(static_cast<size_t>(pane->hover));
        else if(pane->hover>=0&&from==pane->remove)self->forgetWallpaper(static_cast<size_t>(pane->hover));
        return 0;
    }
    case WM_NCDESTROY:
        for(const auto prop:{paneProp,inputContainer,ui::surfaceWheelControl})RemovePropW(hwnd,prop);
        self->closeWallpapers(*pane);
        *pane={};
        break;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

// The buttons and the scroll bar: they take the input, and the pane draws what they stand for.
LRESULT CALLBACK App::wallpaperPaneSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    auto& pane=app.wallPane;
    const auto redraw=[&]{
        const auto found=std::find(pane.tiles.begin(),pane.tiles.end(),hwnd);
        const int at=found!=pane.tiles.end()?static_cast<int>(found-pane.tiles.begin()):pane.hover;
        if(at<0||at>=static_cast<int>(pane.items.size()))return;
        const auto tile=app.wallpaperTile(static_cast<size_t>(at));
        InvalidateRect(pane.window,&tile,FALSE);
    };
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:ValidateRect(hwnd,nullptr);return 0;
    case WM_PRINT:case WM_PRINTCLIENT:return 0;
    case WM_MOUSEWHEEL:return SendMessageW(GetParent(hwnd),msg,w,l);
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd,wallpaperPaneSkin,key);
        return DefSubclassProc(hwnd,msg,w,l);
    case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:
        // The outline of the focus is for the keyboard.
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
        break;
    case WM_MOUSEMOVE:case WM_MOUSELEAVE:
        if(msg==WM_MOUSEMOVE){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
        }
        if(GetCapture()!=hwnd){
            app.updateWallpaperHover();
            if(hwnd==pane.star||hwnd==pane.remove)redraw();
        }
        break;
    }
    if(hwnd==pane.bar){
        RECT area{};
        GetClientRect(hwnd,&area);
        const int view=static_cast<int>(height(area)),least=app.p(28),y=GET_Y_LPARAM(l);
        const auto drag=[&]{
            const int travel=view-thumbAt(0,pane.content,view,least).height;
            if(travel>0)app.scrollWallpapers(MulDiv(y-pane.barGrab,pane.content-view,travel));
        };
        switch(msg){
        case WM_LBUTTONDOWN:case WM_LBUTTONDBLCLK:{
            const auto thumb=thumbAt(pane.scroll,pane.content,view,least);
            if(!thumb.height)return 0;
            // A press beside the thumb brings it there, and the drag goes on from that place.
            pane.barGrab=y>=thumb.top&&y<thumb.top+thumb.height?y-thumb.top:thumb.height/2;
            pane.barDragging=true;
            SetCapture(hwnd);
            drag();
            InvalidateRect(pane.window,nullptr,FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:if(pane.barDragging)drag();return 0;
        case WM_LBUTTONUP:case WM_CANCELMODE:
            if(GetCapture()==hwnd)ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            pane.barDragging=false;
            InvalidateRect(pane.window,nullptr,FALSE);
            return 0;
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(msg==WM_SETFOCUS){
        const auto found=std::find(pane.tiles.begin(),pane.tiles.end(),hwnd);
        if(found!=pane.tiles.end()){
            const auto tile=app.wallpaperGrid().tile(static_cast<int>(found-pane.tiles.begin()));
            RECT client{};
            GetClientRect(pane.window,&client);
            const int view=static_cast<int>(height(client));
            app.scrollWallpapers(tile.top<pane.scroll?tile.top:tile.bottom>pane.scroll+view?tile.bottom-view:pane.scroll);
        }
    }
    if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_UPDATEUISTATE)redraw();
    return result;
}
} // namespace dx
