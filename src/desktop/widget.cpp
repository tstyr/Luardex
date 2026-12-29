#include "desktop/widget.h"
#include "core/storage.h"
#include "desktop/wallpaper.h"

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
// The days of this week, one for each name of a day. Those of another month are left out.
void addWeek(WidgetLines& lines,const SYSTEMTIME& today) {
    for(int i=0;i<7;++i) {
        const int day=static_cast<int>(today.wDay)-static_cast<int>(today.wDayOfWeek)+i;
        SYSTEMTIME check=today;check.wDay=static_cast<WORD>(day);
        FILETIME value{};
        lines.push_back(day>=1&&day<=31&&SystemTimeToFileTime(&check,&value)?std::to_wstring(day):L"—");
    }
}
const wchar_t* windowName(BuiltInWidget kind) {
    switch(kind){
    case BuiltInWidget::clock:return L"時計ウィジェット";
    case BuiltInWidget::weather:return L"天気ウィジェット";
    default:return L"システム情報ウィジェット";
    }
}
}
void WidgetWindow::clear(){
    picture_.close();
    if(window_&&IsWindow(window_))DestroyWindow(window_);
    window_=parent_=nullptr;
    retry_=0;
}
bool WidgetWindow::attachFailed(){
    clear();
    retry_=ticks()+10000;
    return false;
}
std::optional<RECT> WidgetWindow::area() const {
    RECT box{};
    if(!visible()||!GetWindowRect(window_,&box))return std::nullopt;
    return box;
}
bool WidgetWindow::place(const RECT& box) {
    const auto parent=GetAncestor(window_,GA_PARENT);
    if(!anew_&&parent&&parent==parent_){
        // Only elsewhere on the same desktop. Going through attach() again could show it below the wallpaper.
        POINT origin{box.left,box.top};
        return ScreenToClient(parent,&origin)&&SetWindowPos(window_,nullptr,origin.x,origin.y,width(box),height(box),
            SWP_NOZORDER|SWP_NOACTIVATE);
    }
    if(GetWindowLongPtrW(window_,GWL_STYLE)&WS_POPUP){
        const auto previous=GetWindowLongPtrW(window_,GWL_STYLE);
        SetWindowLongPtrW(window_,GWL_STYLE,(previous&~static_cast<LONG_PTR>(WS_POPUP))|WS_CHILD);
    }
    parent_=DesktopHost::attach(window_,box,HWND_TOP);
    anew_=false;
    return parent_!=nullptr;
}
// The new picture takes the place of the old one in one step, so nothing half drawn is ever on screen.
bool WidgetWindow::present() {
    SIZE size{width(box_),height(box_)};
    const auto picture=drawWidget(style_,size,lines_);
    if(!picture){log(L"Widget picture unavailable");return false;}
    if(!picture_.show(window_,picture->dc,size,static_cast<BYTE>(std::clamp(opacity_,35,100)*255/100))){
        log(L"Widget picture not shown");
        return false;
    }
    ++pictures_;
    return true;
}
bool WidgetWindow::update(const WidgetStyle& style,const RECT& box,int opacity,WidgetLines lines) {
    if(!due())return true;
    const bool fresh=!window_||!IsWindow(window_);
    const bool moved=fresh||anew_||!EqualRect(&box,&box_);
    const bool redraw=fresh||style!=style_||opacity!=opacity_||lines!=lines_||
        width(box)!=width(box_)||height(box)!=height(box_);
    style_=style;box_=box;opacity_=opacity;lines_=std::move(lines);
    if(fresh){
        WNDCLASSW cls{};cls.lpfnWndProc=proc;cls.hInstance=instance();cls.lpszClassName=L"DesktopExtension.Widget";
        RegisterClassW(&cls);
        anew_=true;
        window_=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_NOREDIRECTIONBITMAP,
            cls.lpszClassName,windowName(style.kind),WS_POPUP,0,0,1,1,nullptr,nullptr,instance(),this);
        if(!window_)return attachFailed();
    }
    // Shown last: a new window appears with its picture.
    if((moved&&!place(box))||(redraw&&!present()))return attachFailed();
    if(!IsWindowVisible(window_))ShowWindow(window_,SW_SHOWNOACTIVATE);
    return true;
}
WidgetLines widgetLines(BuiltInWidget kind,const std::wstring& text) {
    if(kind!=BuiltInWidget::clock)return {text};
    SYSTEMTIME now{};
    GetLocalTime(&now);
    WidgetLines lines{localTime(now),localDate(now)};
    addWeek(lines,now);
    return lines;
}
void WidgetHost::clear(){shown_.clear();concealed_=false;}
void WidgetHost::conceal(){
    concealed_=true;
    for(const auto& each:shown_)each.window->hide();
}
bool WidgetHost::needsTick() const {
    if(!asked_)return true; // The start leaves the widgets to the first tick.
    if(concealed_)return true; // For those that stand in for them.
    bool clock=false;
    for(const auto& each:shown_){
        // Weather, settings and display changes arrive separately. Still recover if Explorer
        // destroys a child window or the desktop was unavailable at startup.
        if(!each.window->visible()){if(each.window->due())return true;continue;}
        if(each.kind==BuiltInWidget::stats)return true;
        clock=clock||each.kind==BuiltInWidget::clock;
    }
    if(!clock)return false;
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return now.wMinute!=time_.wMinute||now.wHour!=time_.wHour||now.wDay!=time_.wDay||
        now.wMonth!=time_.wMonth||now.wYear!=time_.wYear;
}
bool WidgetHost::update(RECT display,UINT dpi,const WidgetItems& items,const std::wstring& face) {
    asked_=true;
    concealed_=false;
    if(!EqualRect(&display,&display_))relayout();
    display_=display;
    std::vector<WidgetTile> tiles;
    for(const auto& item:items)if(!item.spot)tiles.push_back({item.kind,item.corner});
    const auto boxes=stackWidgets(display,dpi,tiles);
    // Those that stay keep their windows; the rest go with the old list.
    auto before=std::exchange(shown_,{});
    for(const auto& item:items){
        const auto kept=std::find_if(before.begin(),before.end(),[&](const Shown& each){
            return each.window&&each.id==item.id&&each.kind==item.kind;
        });
        shown_.push_back({item.id,item.kind,kept==before.end()?std::make_unique<WidgetWindow>():std::move(kept->window)});
    }
    before.clear();
    if(std::any_of(items.begin(),items.end(),[](const WidgetItem& item){return item.kind==BuiltInWidget::clock;}))
        GetLocalTime(&time_);
    bool attached=true;
    size_t tile=0;
    for(size_t i=0;i<items.size();++i){
        const auto& item=items[i];
        const RECT box=item.spot?item.spot->box:boxes[tile++];
        attached&=shown_[i].window->update({item.kind,item.spot?item.spot->dpi:dpi,item.transparent,face},box,
            item.opacity,widgetLines(item.kind,item.text));
    }
    return attached;
}
unsigned WidgetHost::pictures(const std::wstring& id) const {
    for(const auto& each:shown_)if(each.id==id)return each.window->pictures();
    return 0;
}
std::vector<RECT> WidgetHost::areas() const {
    std::vector<RECT> result;
    for(const auto& each:shown_)if(const auto box=each.window->area())result.push_back(*box);
    return result;
}
LRESULT CALLBACK WidgetWindow::proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE){
        auto data=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(data->lpCreateParams));
    }
    if(msg==WM_NCDESTROY){
        auto self=reinterpret_cast<WidgetWindow*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(self&&self->window_==hwnd)self->window_=nullptr;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
    }
    if(msg==WM_NCHITTEST)return HTTRANSPARENT;
    if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
    if(msg==WM_ERASEBKGND)return 1;
    return DefWindowProcW(hwnd,msg,w,l);
}
}
