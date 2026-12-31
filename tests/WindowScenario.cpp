#include <windows.h>
#include <string>
#include <string_view>
#include <shellapi.h>
#include <fstream>
#include <array>
#include <chrono>
#include "graphics/glass.h"

namespace {
std::wstring scene;
constexpr wchar_t fixtureClass[] = L"DesktopExtension.Test.WindowScenario";
void paintScene(HDC dc, RECT area) {
    const bool light=scene==L"light", busy=scene==L"busy";
    if(scene==L"text"){
        const auto paper=CreateSolidBrush(RGB(248,249,252));
        FillRect(dc,&area,paper);DeleteObject(paper);
        const auto font=CreateFontW(-25,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Cascadia Mono");
        const auto old=SelectObject(dc,font);
        SetBkMode(dc,TRANSPARENT);
        constexpr std::wstring_view line=L"layout    |    display scale    |    media transport    |    appearance    |    canvas";
        for(int y=18,index=0;y<area.bottom;y+=36,++index){
            SetTextColor(dc,index%2?RGB(48,60,79):RGB(10,17,27));
            for(int x=35;x<area.right;x+=1080)TextOutW(dc,x+(index%4)*31,y,line.data(),static_cast<int>(line.size()));
        }
        SelectObject(dc,old);DeleteObject(font);
        return;
    }
    const auto color=[&](int k){
        if(light)return RGB(220-k/3,225-k/5,194-k/5);
        if(busy)return RGB(54+k/7,91-k/4,103+k/7);
        return RGB(23+k/8,49+k/4,55+k/5);
    };
    const int size=12;
    for(int y=0;y<area.bottom;y+=size){
        const int weight=static_cast<int>(y*160/area.bottom);
        auto brush=CreateSolidBrush(color(weight));
        RECT band{0,y,area.right,y+size};FillRect(dc,&band,brush);DeleteObject(brush);
    }
    if(busy){
        auto pen=CreatePen(PS_SOLID,12,RGB(189,139,88));const auto old=SelectObject(dc,pen);
        for(int i=-700;i<area.right;i+=146){
            MoveToEx(dc,i,0,nullptr);LineTo(dc,i+610,area.bottom);
        }
        SelectObject(dc,old);DeleteObject(pen);
    }
    POINT ridge[]{{0,area.bottom*3/5},{area.right/5,area.bottom/2},{area.right*2/5,area.bottom*3/5},
        {area.right*3/4,area.bottom*2/5},{area.right,area.bottom*3/5},{area.right,area.bottom},{0,area.bottom}};
    auto brush=CreateSolidBrush(light?RGB(143,168,145):RGB(18,56,56));
    auto oldBrush=SelectObject(dc,brush);auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
    Polygon(dc,ridge,static_cast<int>(std::size(ridge)));
    SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(brush);
}
std::wstring windowClass(HWND hwnd) {
    wchar_t name[160]{};
    GetClassNameW(hwnd,name,static_cast<int>(std::size(name)));
    return name;
}
void showStage(HWND window) {
    const auto bar = FindWindowW(L"DesktopExtension.Bar", nullptr);
    DWORD product{};
    GetWindowThreadProcessId(bar, &product);
    HWND backing{};
    for (auto current = GetTopWindow(nullptr); current; current = GetWindow(current, GW_HWNDNEXT)) {
        DWORD currentProcess{};
        GetWindowThreadProcessId(current, &currentProcess);
        if (product && currentProcess == product && IsWindowVisible(current) &&
            (GetWindowLongPtrW(current, GWL_EXSTYLE) & WS_EX_TOPMOST)) backing = current;
    }
    SetWindowPos(window, backing ? backing : HWND_TOP, 0, 0, 0, 0,
        SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
}
int checkSurface(const std::wstring& path) {
    auto bar=FindWindowW(L"DesktopExtension.Bar",nullptr);
    RECT rect{};
    if(!bar||!IsWindowVisible(bar)||!GetWindowRect(bar,&rect))return 3;
    std::wofstream result(path.c_str());
    if(!result)return 4;
    const POINT corners[]{{rect.left+2,rect.top+2},{rect.right-3,rect.top+2},
        {rect.left+2,rect.bottom-3},{rect.right-3,rect.bottom-3}};
    bool pass=true;
    for(const auto point:corners){
        const auto actual=windowClass(WindowFromPoint(point));
        result<<L"corner "<<point.x<<L","<<point.y<<L" "<<actual<<L"\n";
        pass=pass&&actual==fixtureClass;
    }
    const POINT center{(rect.left+rect.right)/2,(rect.top+rect.bottom)/2};
    auto centerWindow=WindowFromPoint(center);
    const auto centerClass=windowClass(centerWindow);
    result<<L"center "<<centerClass<<L"\n";
    pass=pass&&(GetAncestor(centerWindow,GA_ROOT)==bar||centerClass==L"DesktopExtension.MaterialInput");
    result<<L"width="<<rect.right-rect.left<<L" height="<<rect.bottom-rect.top<<L" dpi="<<GetDpiForWindow(bar)<<L"\n";
    return pass?0:5;
}
int checkGeometry(const std::wstring& path) {
    std::wofstream result(path.c_str());
    if (!result) return 4;
    bool all = true;
    for (const UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto p = [dpi](int value) { return dx::dip(value, dpi); };
        for (const auto& shape : {dx::ui::SurfaceShape{p(570), p(38), p(19)},
            dx::ui::SurfaceShape{p(430), p(362), p(26)}}) {
            const auto region = shape.region();
            bool valid = region && !PtInRegion(region, 2, 2) &&
                !PtInRegion(region, shape.width - 3, 2) &&
                !PtInRegion(region, 2, shape.height - 3) &&
                !PtInRegion(region, shape.width - 3, shape.height - 3) &&
                PtInRegion(region, shape.width / 2, shape.height / 2);
            for (int y = 0; valid && y < shape.height; ++y) {
                for (int x = 0; valid && x < shape.radius + 2; ++x) {
                    const int mirrored = shape.width - 1 - x;
                    valid = (PtInRegion(region, x, y) != FALSE) == shape.contains(x, y) &&
                        (PtInRegion(region, mirrored, y) != FALSE) == shape.contains(mirrored, y);
                }
            }
            if (region) DeleteObject(region);
            result << dpi << L" DPI: " << shape.width << L"x" << shape.height << L" r=" << shape.radius
                << (valid ? L" PASS\n" : L" FAIL\n");
            all = all && valid;
        }
    }
    return all ? 0 : 6;
}
int checkBarControls(const std::wstring& path) {
    std::wofstream result(path.c_str());
    if (!result) return 4;
    const auto bar = FindWindowW(L"DesktopExtension.Bar", nullptr);
    RECT barBounds{};
    if (!bar || !IsWindowVisible(bar) || !GetWindowRect(bar, &barBounds)) {
        result << L"Top bar is not visible\n";
        return 3;
    }

    bool pass = true;
    for (const int id : {5, 7}) { // The clock and control center are always present.
        const auto button = GetDlgItem(bar, id);
        RECT bounds{}, inside{};
        const bool visible = button && IsWindowVisible(button) && GetWindowRect(button, &bounds);
        const bool laidOut = visible && IntersectRect(&inside, &barBounds, &bounds) && EqualRect(&inside, &bounds) &&
            bounds.top==barBounds.top&&bounds.bottom==barBounds.bottom&&
            bounds.right-bounds.left>=dx::dip(44,GetDpiForWindow(bar));
        result << L"Top bar button " << id << L": " << bounds.right - bounds.left << L"x"
               << bounds.bottom - bounds.top << (laidOut ? L" PASS\n" : L" FAIL\n");
        pass = pass && laidOut;
    }
    // The bar is color keyed, so without its input backing the empty parts let clicks through.
    const LONG middle = (barBounds.left + barBounds.right) / 2;
    for (const POINT point : {POINT{middle, barBounds.top + 1}, POINT{middle, barBounds.bottom - 2}}) {
        const auto hit = WindowFromPoint(point);
        const auto type = windowClass(hit);
        const bool solid = GetAncestor(hit, GA_ROOT) == bar || type == L"DesktopExtension.MaterialInput";
        result << L"Top bar input at " << point.x << L"," << point.y << L": " << type << (solid ? L" PASS\n" : L" FAIL\n");
        pass = pass && solid;
    }
    return pass ? 0 : 10;
}
int checkAppGridIcons(const std::wstring& path) {
    std::wofstream result(path.c_str());
    if(!result)return 4;
    const auto panelClass=L"DesktopExtension.Panel";
    const auto title=L"Luardex アプリ一覧";
    HWND tile{};
    bool requested{};
    const auto deadline=GetTickCount64()+8000;
    while(GetTickCount64()<deadline){
        if(const auto tool=FindWindowW(panelClass,title)){
            tile=GetDlgItem(tool,500);
            if(IsWindowVisible(tile))break;
        }else if(!requested){
            const auto dock=FindWindowW(L"DesktopExtension.Dock",nullptr);
            if(IsWindowVisible(GetDlgItem(dock,1000)))
                requested=PostMessageW(dock,WM_COMMAND,MAKEWPARAM(1000,BN_CLICKED),0)!=FALSE;
        }
        Sleep(20);
    }
    RECT area{};
    if(!IsWindowVisible(tile)||!GetClientRect(tile,&area)){
        result<<L"No app grid tile became visible\n";
        return 3;
    }

    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth=area.right;
    bitmap.bmiHeader.biHeight=-area.bottom;
    bitmap.bmiHeader.biPlanes=1;
    bitmap.bmiHeader.biBitCount=32;
    void* pixels{};
    const auto dc=CreateCompatibleDC(nullptr);
    const auto image=CreateDIBSection(dc,&bitmap,DIB_RGB_COLORS,&pixels,nullptr,0);
    const auto previous=dc&&image?SelectObject(dc,image):nullptr;
    int ink{};
    if(previous&&PrintWindow(tile,dc,PW_RENDERFULLCONTENT)){
        // Sample above the label and inside the card's border.
        const auto colors=static_cast<const DWORD*>(pixels);
        const int top=area.bottom/5,left=area.right/4;
        const auto background=colors[top*area.right+left]&0x00ffffff;
        for(int y=top;y<area.bottom*2/5;++y)
            for(int x=left;x<area.right*3/4;++x)
                if((colors[y*area.right+x]&0x00ffffff)!=background)++ink;
    }
    if(previous)SelectObject(dc,previous);
    if(image)DeleteObject(image);
    if(dc)DeleteDC(dc);
    result<<L"Visible pixels in the app tile icon area: "<<ink<<L"\n";
    return ink>=8?0:12;
}
int checkDropdown(const std::wstring& path) {
    std::wofstream result(path.c_str());
    if(!result)return 4;
    const auto bar=FindWindowW(L"DesktopExtension.Bar",nullptr);
    const auto detail=FindWindowW(L"DesktopExtension.Dropdown",nullptr);
    RECT original{};
    if(!bar||!detail||!IsWindowVisible(bar)||!GetWindowRect(bar,&original))return 3;
    BOOL animations=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    MONITORINFO monitor{sizeof(monitor)};
    if(!GetMonitorInfoW(MonitorFromWindow(bar,MONITOR_DEFAULTTONEAREST),&monitor))return 3;
    const auto margin=dx::dip(10,GetDpiForWindow(bar));
    std::array<RECT,9> originalTabs{};
    for(int id=1;id<=9;++id)GetWindowRect(GetDlgItem(bar,id),&originalTabs[id-1]);
    const auto unchanged=[&]{
        RECT bounds{};
        if(!GetWindowRect(bar,&bounds)||!EqualRect(&bounds,&original))return false;
        for(int id=1;id<=9;++id){
            RECT tab{};
            GetWindowRect(GetDlgItem(bar,id),&tab);
            if(!EqualRect(&tab,&originalTabs[id-1]))return false;
        }
        return true;
    };
    const auto waitFor=[&](auto finished){
        const auto deadline=GetTickCount64()+3000;
        do {
            if(!unchanged())return false;
            if(finished())return true;
            Sleep(10);
        }while(GetTickCount64()<deadline);
        return false;
    };
    const auto titleOf=[&]{
        wchar_t text[160]{};
        GetWindowTextW(detail,text,static_cast<int>(std::size(text)));
        return std::wstring(text);
    };
    const auto opened=[&](int module,int control,std::wstring_view title={}){
        bool faded=false,cropped=false;
        RECT settledBounds{};
        const bool settled=waitFor([&]{
            RECT bounds{},clip{};
            if(!IsWindowVisible(detail)||(control&&!IsWindowVisible(GetDlgItem(detail,control)))||
                (!title.empty()&&!titleOf().starts_with(title))||!GetWindowRect(detail,&bounds))return false;
            BYTE opacity{};
            DWORD key{},flags{};
            if(!GetLayeredWindowAttributes(detail,&key,&opacity,&flags)||!(flags&LWA_ALPHA))return false;
            faded|=opacity>1&&opacity<255;
            cropped|=GetWindowRgnBox(detail,&clip)==ERROR||clip.bottom<bounds.bottom-bounds.top||bounds.top<=original.bottom;
            settledBounds=bounds;
            return opacity==255;
        });
        const auto tab=originalTabs[module-1];
        const auto popupWidth=settledBounds.right-settledBounds.left;
        const auto expected=std::clamp<LONG>((tab.left+tab.right-popupWidth)/2,
            monitor.rcWork.left+margin,monitor.rcWork.right-margin-popupWidth);
        result<<L"Module "<<module<<L" center="<<(tab.left+tab.right)/2<<L" popup left="<<settledBounds.left
              <<L" expected="<<expected<<L"\n";
        return settled&&!cropped&&!IsRectEmpty(&tab)&&std::abs(settledBounds.left-expected)<=1&&(!animations||faded);
    };
    const auto click=[&](int id){return PostMessageW(bar,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(GetDlgItem(bar,id)));};
    const auto hoverIsQuiet=[](HWND button){
        DWORD_PTR handled{};
        return button&&SendMessageTimeoutW(button,WM_MOUSEMOVE,0,MAKELPARAM(10,10),SMTO_ABORTIFHUNG,1000,&handled)&&
            !GetPropW(button,L"DesktopExtension.ButtonHover");
    };
    bool quietTopBar=true;
    for(int id=1;id<=9;++id){
        const auto button=GetDlgItem(bar,id);
        if(!IsWindowVisible(button))continue;
        DWORD_PTR handled{};
        const bool quiet=hoverIsQuiet(button)&&
            SendMessageTimeoutW(bar,dx::ui::WM_SURFACE_HOVER,reinterpret_cast<WPARAM>(button),0,SMTO_ABORTIFHUNG,1000,&handled)&&
            !GetPropW(button,L"DesktopExtension.ButtonHover");
        quietTopBar=quietTopBar&&quiet;
        result<<L"Top bar module "<<id<<L" is quiet on hover: "<<(quiet?L"PASS\n":L"FAIL\n");
    }
    const bool control=quietTopBar&&click(7)&&opened(7,113);
    result<<L"Control area opens under its tab: "<<(control?L"PASS\n":L"FAIL\n");
    const bool quietControl=control&&hoverIsQuiet(GetDlgItem(bar,7))&&hoverIsQuiet(GetDlgItem(detail,113));
    result<<L"Control and its Settings button are quiet on hover: "<<(quietControl?L"PASS\n":L"FAIL\n");
    const bool weather=quietControl&&click(9)&&opened(9,120);
    result<<L"Weather opens under its own tab: "<<(weather?L"PASS\n":L"FAIL\n");
    RECT forecastBounds{},weatherSource{},weatherSettings{};
    const bool weatherActions=weather&&GetWindowRect(detail,&forecastBounds)&&GetWindowRect(GetDlgItem(detail,121),&weatherSource)&&
        GetWindowRect(GetDlgItem(detail,120),&weatherSettings)&&weatherSource.left>=forecastBounds.left&&
        weatherSettings.right<=forecastBounds.right&&weatherSource.right<weatherSettings.left&&
        weatherSource.top==weatherSettings.top&&weatherSource.bottom<forecastBounds.bottom;
    result<<L"Weather attribution and settings fit in the footer: "<<(weatherActions?L"PASS\n":L"FAIL\n");
    const bool closing=weatherActions&&click(9);
    Sleep(35);
    const bool reverse=closing&&click(9)&&opened(9,120);
    result<<L"Reverse a closing panel: "<<(reverse?L"PASS\n":L"FAIL\n");
    const bool clock=reverse&&click(5)&&opened(5,134,L"Luardex カレンダー ");
    result<<L"Clock opens a calendar under the clock: "<<(clock?L"PASS\n":L"FAIL\n");

    using namespace std::chrono;
    SYSTEMTIME local{};GetLocalTime(&local);
    const auto current=year{local.wYear}/local.wMonth;
    const auto calendarTitle=[](year_month month){
        return L"Luardex カレンダー "+std::to_wstring(int(month.year()))+L"年 "+
            std::to_wstring(unsigned(month.month()))+L"月";
    };
    const auto browseMonth=[&](int id,year_month month){
        return PostMessageW(detail,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),reinterpret_cast<LPARAM>(GetDlgItem(detail,id)))&&
            waitFor([&]{return titleOf()==calendarTitle(month);});
    };
    const bool navigation=clock&&titleOf()==calendarTitle(current)&&browseMonth(135,current+months{1})&&
        browseMonth(134,current)&&browseMonth(134,current-months{1})&&browseMonth(136,current);
    result<<L"Calendar month navigation and Today: "<<(navigation?L"PASS\n":L"FAIL\n");
    const bool metrics=navigation&&PostMessageW(bar,WM_APP+27,9,0)&&
        opened(4,0,L"Luardex システム監視")&&!GetDlgItem(detail,134);
    result<<L"The monitor route opens system monitoring under CPU/RAM: "<<(metrics?L"PASS\n":L"FAIL\n");
    const bool media=metrics&&click(3)&&opened(3,102);
    const auto play=GetDlgItem(detail,102);
    const bool quietMedia=media&&hoverIsQuiet(GetDlgItem(bar,3))&&hoverIsQuiet(play);
    RECT playerBounds{},playBounds{},previousTrack{},nextTrack{};
    const bool centered=quietMedia&&GetWindowRect(detail,&playerBounds)&&GetWindowRect(play,&playBounds)&&
        GetWindowRect(GetDlgItem(detail,101),&previousTrack)&&GetWindowRect(GetDlgItem(detail,103),&nextTrack)&&
        std::abs((playerBounds.left+playerBounds.right)-(playBounds.left+playBounds.right))<=2&&
        std::abs((previousTrack.left+nextTrack.right)-(playBounds.left+playBounds.right))<=2;
    result<<L"Media hover is quiet and transport buttons are centered: "<<(centered?L"PASS\n":L"FAIL\n");
    // The wallpapers have no button on the bar: their route opens them where Control Center opens.
    const bool remaining=centered&&click(6)&&opened(6,104)&&PostMessageW(bar,WM_APP+27,7,0)&&opened(7,0,L"Luardex 壁紙");
    result<<L"Notifications open under their own tab, and wallpapers under Control Center: "<<(remaining?L"PASS\n":L"FAIL\n");
    const bool escape=remaining&&PostMessageW(detail,WM_KEYDOWN,VK_ESCAPE,0)&&waitFor([&]{return !IsWindowVisible(detail);});
    result<<L"Close detail with Escape: "<<(escape?L"PASS\n":L"FAIL\n");
    const bool reopenClock=escape&&click(5)&&opened(5,134,L"Luardex カレンダー ");
    const bool closeClock=reopenClock&&click(5)&&waitFor([&]{return !IsWindowVisible(detail);});
    const bool reopenControl=closeClock&&click(7)&&opened(7,113);
    result<<L"Close the calendar with its clock tab and reopen Control Center: "
          <<(reopenControl?L"PASS\n":L"FAIL\n");
    const auto clickControlAt=[&](POINT screen){
        const auto hit=WindowFromPoint(screen);
        const auto targetClass=windowClass(hit);
        const bool barInput=targetClass==L"DesktopExtension.MaterialInput"&&
            reinterpret_cast<HWND>(GetWindowLongPtrW(hit,GWLP_USERDATA))==bar;
        if(hit!=GetDlgItem(bar,7)&&!barInput){
            result<<L"Unexpected hit at "<<screen.x<<L","<<screen.y<<L": "<<targetClass<<L"\n";
            return false;
        }
        if(!ScreenToClient(hit,&screen))return false;
        const auto position=MAKELPARAM(screen.x,screen.y);
        DWORD_PTR handled{};
        return SendMessageTimeoutW(hit,WM_LBUTTONDOWN,MK_LBUTTON,position,SMTO_ABORTIFHUNG,1000,&handled)&&
            SendMessageTimeoutW(hit,WM_LBUTTONUP,0,position,SMTO_ABORTIFHUNG,1000,&handled);
    };
    // The button reaches into the round end of the bar, where clicks go through: stay in its middle.
    const auto controlCenter=(originalTabs[6].left+originalTabs[6].right)/2;
    const bool edgeClose=reopenControl&&clickControlAt({controlCenter,original.bottom-2})&&
        waitFor([&]{return !IsWindowVisible(detail);});
    result<<L"Close at the bottom edge: "<<(edgeClose?L"PASS\n":L"FAIL\n");
    const bool edgeOpen=edgeClose&&clickControlAt({controlCenter,original.top+1})&&opened(7,113);
    result<<L"Reopen at the top edge: "<<(edgeOpen?L"PASS\n":L"FAIL\n");
    return edgeOpen?0:11;
}
struct SurfaceLocation {
    const wchar_t* className;
    HWND window{};
};
BOOL CALLBACK findChildSurface(HWND window, LPARAM data) {
    auto& location = *reinterpret_cast<SurfaceLocation*>(data);
    if (IsWindowVisible(window) && windowClass(window) == location.className) {
        location.window = window;
        return FALSE;
    }
    return TRUE;
}
BOOL CALLBACK findSurface(HWND window, LPARAM data) {
    if (!findChildSurface(window, data)) return FALSE;
    EnumChildWindows(window, findChildSurface, data);
    return reinterpret_cast<SurfaceLocation*>(data)->window == nullptr;
}
int locateSurface(const std::wstring& path, const wchar_t* className) {
    SurfaceLocation location{className};
    EnumWindows(findSurface, reinterpret_cast<LPARAM>(&location));
    RECT bounds{};
    if (!location.window || !GetWindowRect(location.window, &bounds)) return 7;
    std::wofstream result(path.c_str());
    if (!result) return 4;
    result << bounds.left << L"," << bounds.top << L"," << bounds.right << L"," << bounds.bottom << L"\n";
    return 0;
}
int locateActiveSettings(const std::wstring& path) {
    const auto window=FindWindowW(L"DesktopExtension.Panel",L"Luardex 設定");
    RECT bounds{};
    if(!window||GetForegroundWindow()!=window||!GetWindowRect(window,&bounds))return 9;
    std::wofstream result(path.c_str());
    if(!result)return 4;
    result<<bounds.left<<L","<<bounds.top<<L","<<bounds.right<<L","<<bounds.bottom<<L"\n";
    return 0;
}
int checkSettingsResize(const std::wstring& path) {
    const auto settings=FindWindowW(L"DesktopExtension.Panel",L"Luardex 設定");
    RECT bounds{};
    if(!settings||!IsWindowVisible(settings)||!GetWindowRect(settings,&bounds))return 7;
    std::wofstream result(path,std::ios::app);
    if(!result)return 4;
    const auto dpi=GetDpiForWindow(settings);
    const int inset=MulDiv(2,dpi,96),corner=MulDiv(18,dpi,96);
    const auto left=bounds.left+inset,right=bounds.right-inset-1;
    const auto top=bounds.top+inset,bottom=bounds.bottom-inset-1;
    const auto x=(bounds.left+bounds.right)/2,y=(bounds.top+bounds.bottom)/2;
    const struct { POINT point; DWORD_PTR expected; } checks[]{
        {{left,y},HTLEFT},{{right,y},HTRIGHT},{{x,top},HTTOP},{{x,bottom},HTBOTTOM},
        {{left,bounds.top+corner},HTTOPLEFT},{{right,bounds.top+corner},HTTOPRIGHT},
        {{left,bounds.bottom-corner},HTBOTTOMLEFT},{{right,bounds.bottom-corner},HTBOTTOMRIGHT},
        {{x,y},HTCLIENT}
    };
    bool passed=true;
    for(const auto& check:checks){
        DWORD_PTR hit{};
        const auto replied=SendMessageTimeoutW(settings,WM_NCHITTEST,0,MAKELPARAM(check.point.x,check.point.y),
            SMTO_ABORTIFHUNG,500,&hit);
        result<<L"settings resize dpi="<<dpi<<L" expected="<<check.expected<<L" actual="<<hit
            <<(replied&&hit==check.expected?L" PASS\n":L" FAIL\n");
        passed=passed&&replied&&hit==check.expected;
    }
    return passed?0:8;
}
int checkSettings(const std::wstring& path,const std::wstring& page) {
    const auto settings=FindWindowW(L"DesktopExtension.Panel",L"Luardex 設定");
    if(!settings||!IsWindowVisible(settings))return 7;
    std::wofstream result(path,std::ios::app);
    if(!result)return 4;
    RECT bounds{};GetClientRect(settings,&bounds);
    HWND body{};
    LONG rightmost{};
    int panes{};
    for(auto view=GetWindow(settings,GW_CHILD);view;view=GetWindow(view,GW_HWNDNEXT)){
        if(windowClass(view)!=L"DesktopExtension.SettingsViewport")continue;
        RECT rect{};GetWindowRect(view,&rect);
        ++panes;
        if(!body||rect.left>rightmost){body=view;rightmost=rect.left;}
    }
    int controls=0,overlaps=0,horizontalOverflow=0;
    if(body){
        RECT viewport{};GetWindowRect(body,&viewport);
        std::vector<RECT> tested;
        for(auto item=GetWindow(body,GW_CHILD);item;item=GetWindow(item,GW_HWNDNEXT)){
            RECT box{};GetWindowRect(item,&box);
            ++controls;
            if(box.left<viewport.left||box.right>viewport.right)++horizontalOverflow;
            for(const auto& prior:tested){
                RECT common{};
                if(IntersectRect(&common,&prior,&box))++overlaps;
            }
            tested.push_back(box);
        }
    }
    const bool videoSetting=body&&GetDlgItem(body,320)!=nullptr;
    const bool expectVideoSetting=page==L"wallpaper"||page==L"performance";
    const bool ok=panes==2&&controls>0&&!overlaps&&!horizontalOverflow&&videoSetting==expectVideoSetting;
    result<<page<<L" dpi="<<GetDpiForWindow(settings)<<L" client="<<bounds.right<<L"x"<<bounds.bottom
        <<L" panes="<<panes<<L" controls="<<controls<<L" overlaps="<<overlaps<<L" overflow="<<horizontalOverflow
        <<L" videoPower="<<videoSetting<<(ok?L" PASS\n":L" FAIL\n");
    return ok?0:8;
}
}

LRESULT CALLBACK message(HWND hwnd, UINT event, WPARAM w, LPARAM l) {
    if (event == WM_CLOSE) { DestroyWindow(hwnd); return 0; }
    if (event == WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (event == WM_PAINT) {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        RECT bounds{};
        GetClientRect(hwnd, &bounds);
        if(!scene.empty()){
            paintScene(dc,bounds);
            EndPaint(hwnd,&paint);return 0;
        }
        HBRUSH brush = CreateSolidBrush(RGB(34,49,77));
        FillRect(dc, &bounds, brush);
        DeleteObject(brush);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(243,246,255));
        DrawTextW(dc,L"DesktopExtension · native window scenario",-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        EndPaint(hwnd,&paint);return 0;
    }
    return DefWindowProcW(hwnd,event,w,l);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int) {
    int argc{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const std::wstring mode = argc > 1 ? argv[1] : L"normal";
    const std::wstring detail = argc > 2 ? argv[2] : L"";
    const std::wstring page = argc > 3 ? argv[3] : L"";
    if (argv) LocalFree(argv);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(mode==L"check-surface")return checkSurface(detail);
    if(mode==L"check-geometry")return checkGeometry(detail);
    if(mode==L"check-bar-controls")return checkBarControls(detail);
    if(mode==L"check-app-grid-icons")return checkAppGridIcons(detail);
    if(mode==L"check-dropdown")return checkDropdown(detail);
    if(mode==L"locate-widget")return locateSurface(detail,L"DesktopExtension.Widget");
    if(mode==L"locate-tooltip")return locateSurface(detail,L"DesktopExtension.Tooltip");
    if(mode==L"locate-settings")return locateActiveSettings(detail);
    if(mode==L"locate-dock")return locateSurface(detail,L"DesktopExtension.Dock");
    if(mode==L"check-settings-resize")return checkSettingsResize(detail);
    if(mode==L"check-settings")return checkSettings(detail,page);
    if(mode==L"stage")scene=detail.empty()?L"light":detail;
    WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=message;cls.lpszClassName=fixtureClass;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&cls)) return 2;
    int w=GetSystemMetrics(SM_CXSCREEN),h=GetSystemMetrics(SM_CYSCREEN);
    const bool fullscreen=mode==L"fullscreen";
    const bool plain=mode==L"plain";
    const bool stage=!scene.empty();
    HWND window = CreateWindowExW(0,cls.lpszClassName,stage?L"DesktopExtension · controlled render background":L"DesktopExtension · window scenario",
        fullscreen||stage?WS_POPUP:WS_OVERLAPPEDWINDOW,fullscreen||stage?0:w/3,fullscreen||stage?0:plain?80:h-h/3-8,
        fullscreen||stage?w:w/3,fullscreen?h:stage?h-72:h/3,nullptr,nullptr,instance,nullptr);
    if (!window) return 2;
    if (stage) showStage(window);
    else {
        ShowWindow(window,mode==L"maximized"?SW_SHOWMAXIMIZED:SW_SHOWNORMAL);
        SetForegroundWindow(window);
    }
    UpdateWindow(window);
    MSG packet{};
    while(GetMessageW(&packet,nullptr,0,0)>0){TranslateMessage(&packet);DispatchMessageW(&packet);}
    return 0;
}
