#include "desktop/widget.h"
#include "desktop/wallpaper.h"
#include "graphics/design.h"

namespace dx {
namespace {
std::wstring localTime(const SYSTEMTIME& now) {
    wchar_t text[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,0,&now,L"HH':'mm",text,static_cast<int>(std::size(text)));
    return text;
}
std::wstring localDate(const SYSTEMTIME& now) {
    wchar_t text[128]{};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT,DATE_LONGDATE,&now,nullptr,text,static_cast<int>(std::size(text)),nullptr);
    return text;
}
}
WidgetHost::~WidgetHost(){clear();}
void WidgetHost::clear(){
    if(window_&&IsWindow(window_))DestroyWindow(window_);
    window_=nullptr;
    retry_=0;
}
bool WidgetHost::attachFailed(){
    clear();
    retry_=ticks()+10000;
    return false;
}
bool WidgetHost::needsTick() const {
    // Weather, settings and display changes arrive separately. Still recover if Explorer
    // destroys the child window or the desktop was unavailable at startup.
    if(!window_||!IsWindowVisible(window_))return ticks()>=retry_;
    if(state_.stats)return true;
    if(!state_.time)return false;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return now.wMinute!=shown_.wMinute||now.wHour!=shown_.wHour||now.wDay!=shown_.wDay||
        now.wMonth!=shown_.wMonth||now.wYear!=shown_.wYear;
}
bool WidgetHost::update(RECT display,UINT dpi,const WidgetState& state) {
    if (!state.time&&!state.stats&&!state.weather){clear();return true;}
    if(ticks()<retry_)return true;
    const bool layout=!window_||!IsWindow(window_)||state.corner!=state_.corner||state.time!=state_.time||
        state.stats!=state_.stats||state.weather!=state_.weather||dpi!=dpi_||!EqualRect(&display,&display_);
    const bool style=layout||state.transparent!=state_.transparent||state.opacity!=state_.opacity;
    if(state.time)GetLocalTime(&shown_);
    auto clock=state.time?localTime(shown_):std::wstring{},date=state.time?localDate(shown_):std::wstring{};
    const bool repaint=style||clock!=clock_||date!=date_||state.forecast!=state_.forecast||
        state.currentStats!=state_.currentStats;
    clock_=std::move(clock);date_=std::move(date);
    state_=state; dpi_=dpi; display_=display;
    if (!window_||!IsWindow(window_)){
        WNDCLASSW cls{};cls.lpfnWndProc=proc;cls.hInstance=instance();cls.lpszClassName=L"DesktopExtension.Widget";
        RegisterClassW(&cls);
        window_=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_LAYERED,
            cls.lpszClassName,L"デスクトップウィジェット",WS_POPUP,0,0,1,1,nullptr,nullptr,instance(),this);
        if (!window_)return attachFailed();
    }
    const int w=dip(255,dpi),h=dip(18+(state.time?130:0)+(state.stats?41:0)+(state.weather?69:0),dpi),margin=dip(24,dpi);
    if (layout){
        const int x=(state.corner&1)?display.right-w-margin:display.left+margin;
        const int y=(state.corner&2)?display.top+margin+dip(44,dpi):display.bottom-h-margin-dip(49,dpi);
        const RECT box{x,y,x+w,y+h};
        if (GetWindowLongPtrW(window_,GWL_STYLE)&WS_POPUP){
            const auto previous=GetWindowLongPtrW(window_,GWL_STYLE);
            SetWindowLongPtrW(window_,GWL_STYLE,(previous&~static_cast<LONG_PTR>(WS_POPUP))|WS_CHILD);
        }
        if (!DesktopHost::attach(window_,box))return attachFailed();
        SetWindowPos(window_,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        auto shape=CreateRoundRectRgn(0,0,w+1,h+1,dip(2*ui::widgetRadius,dpi),dip(2*ui::widgetRadius,dpi));
        if(!SetWindowRgn(window_,shape,TRUE)) DeleteObject(shape);
    }
    if(style)SetLayeredWindowAttributes(window_,RGB(0,0,0),static_cast<BYTE>(std::clamp(state.opacity,35,100)*255/100),
        LWA_ALPHA|(state.transparent?LWA_COLORKEY:0));
    if(repaint)InvalidateRect(window_,nullptr,FALSE);
    if(layout||!IsWindowVisible(window_))ShowWindow(window_,SW_SHOWNOACTIVATE);
    return true;
}
LRESULT CALLBACK WidgetHost::proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE){
        auto data=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(data->lpCreateParams));
    }
    if(msg==WM_NCDESTROY){
        auto self=reinterpret_cast<WidgetHost*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(self&&self->window_==hwnd)self->window_=nullptr;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
    }
    if(msg==WM_NCHITTEST)return HTTRANSPARENT;
    if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_PAINT){
        auto self=reinterpret_cast<WidgetHost*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(self){self->paint(hwnd);return 0;}
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
void WidgetHost::paint(HWND hwnd) {
    PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);
    RECT client{};GetClientRect(hwnd,&client);
    const auto& theme=ui::night;
    auto fill=CreateSolidBrush(state_.transparent?RGB(0,0,0):theme.base);
    FillRect(dc,&client,fill);DeleteObject(fill);
    auto p=[&](int n){return dip(n,dpi_);};
    if (!state_.transparent) ui::card(dc,client,p(ui::widgetRadius),theme.base,theme.line);
    auto text=[&](const std::wstring& content,int x,int y,int w,int h,int size,bool light){
        auto font=CreateFontW(-p(size),0,0,0,size>16?FW_SEMIBOLD:FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        auto old=SelectObject(dc,font);
        RECT r{p(x),p(y),p(x+w),p(y+h)};
        SetBkMode(dc,TRANSPARENT);
        if(state_.transparent){
            RECT shadow=r;OffsetRect(&shadow,1,1);SetTextColor(dc,theme.base);
            DrawTextW(dc,content.c_str(),-1,&shadow,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        }
        SetTextColor(dc,light?theme.text:theme.quiet);
        DrawTextW(dc,content.c_str(),-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        SelectObject(dc,old);DeleteObject(font);
    };
    int y=9;
    if(state_.time){
        text(clock_,17,y,220,47,37,true);
        text(date_,18,y+50,220,24,15,false);
        SYSTEMTIME today{};GetLocalTime(&today);
        SYSTEMTIME month=today;month.wDay=1;
        FILETIME stamp{};SystemTimeToFileTime(&month,&stamp);FileTimeToSystemTime(&stamp,&month);
        std::wstring week;
        for(int i=0;i<7;++i) {
            const int day=static_cast<int>(today.wDay)-static_cast<int>(today.wDayOfWeek)+i;
            if(day<1||day>31){week+=L"  —  ";continue;}
            SYSTEMTIME check=month;check.wDay=static_cast<WORD>(day);
            FILETIME value{};
            if(!SystemTimeToFileTime(&check,&value)){week+=L"  —  ";continue;}
            if(day<10)week+=L"  ";
            week+=std::to_wstring(day)+L"  ";
        }
        text(L"日   月   火   水   木   金   土",18,y+77,223,21,13,false);
        text(week,18,y+100,223,23,13,true);
        y+=130;
    }
    if(state_.weather) {
        text(L"天気",18,y,210,21,13,false);
        text(state_.forecast,18,y+20,217,28,19,true);
        text(L"open-meteo.com",18,y+47,217,20,12,false);
        y+=69;
    }
    if(state_.stats)text(state_.currentStats,18,y,217,31,14,true);
    EndPaint(hwnd,&ps);
}
}
