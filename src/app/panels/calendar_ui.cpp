#include "app/app.h"

namespace dx {
namespace {
std::wstring additionalClockValue(const wchar_t* key,const wchar_t* value) {
    wchar_t data[256]{};
    DWORD size=sizeof(data);
    if(RegGetValueW(HKEY_CURRENT_USER,key,value,RRF_RT_REG_SZ,nullptr,data,&size)!=ERROR_SUCCESS)return {};
    return data;
}

std::chrono::year_month_day localDate() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    return std::chrono::year{time.wYear}/time.wMonth/time.wDay;
}

std::wstring monthCaption(std::chrono::year_month month) {
    return std::to_wstring(int(month.year()))+L"年 "+std::to_wstring(unsigned(month.month()))+L"月";
}

unsigned firstWeekday() {
    DWORD mondayBased=6;
    if(!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT,LOCALE_IFIRSTDAYOFWEEK|LOCALE_RETURN_NUMBER,
        reinterpret_cast<wchar_t*>(&mondayBased),sizeof(mondayBased)/sizeof(wchar_t)))return 0;
    return (mondayBased+1)%7;
}
}

bool App::refreshAdditionalClocks() {
    constexpr std::array keys{L"Control Panel\\TimeDate\\AdditionalClocks\\1",L"Control Panel\\TimeDate\\AdditionalClocks\\2"};
    SYSTEMTIME utc{};
    GetSystemTime(&utc);
    bool changed=false;
    for(size_t i=0;i<keys.size();++i){
        auto& entry=additionalClocks[i];
        DWORD enabled{},size=sizeof(enabled);
        std::wstring name,time;
        if(cfg.showAdditionalClocks&&RegGetValueW(HKEY_CURRENT_USER,keys[i],L"Enable",
            RRF_RT_REG_DWORD,nullptr,&enabled,&size)==ERROR_SUCCESS&&enabled){
            auto zoneId=additionalClockValue(keys[i],L"TzRegKeyName");
            if(zoneId!=entry.zoneId){
                entry.zoneId=std::move(zoneId);
                entry.valid=false;
                for(DWORD zoneIndex=0;!entry.zoneId.empty()&&EnumDynamicTimeZoneInformation(zoneIndex,&entry.zone)==ERROR_SUCCESS;++zoneIndex){
                    if(equal(entry.zone.TimeZoneKeyName,entry.zoneId)){entry.valid=true;break;}
                }
            }
            SYSTEMTIME local{};
            if(entry.valid&&SystemTimeToTzSpecificLocalTimeEx(&entry.zone,&utc,&local)){
                time=clockText(&local);
                name=additionalClockValue(keys[i],L"DisplayName");
                if(name.empty())name=entry.zoneId;
            }
        }
        changed|=entry.name!=name||entry.time!=time;
        entry.name=std::move(name);
        entry.time=std::move(time);
    }
    return changed;
}

int App::additionalClockCount() const {
    return static_cast<int>(std::ranges::count_if(additionalClocks,[](const auto& clock){return !clock.time.empty();}));
}

void App::updateCalendarClocks() {
    const int count=additionalClockCount();
    if(!refreshAdditionalClocks())return;
    measureBar();
    InvalidateRect(barItems[4].button,nullptr,FALSE);
    if(panel==Panel::calendar){
        if(count!=additionalClockCount())layoutDropdown();
        else InvalidateRect(dropdown,nullptr,FALSE);
    }
}

void App::changeCalendarMonth(int direction) {
    if(direction){
        calendarMonth+=std::chrono::months{direction};
    }else{
        const auto today=localDate();
        calendarMonth=today.year()/today.month();
    }
    SetWindowTextW(dropdown,(L"Luardex カレンダー "+monthCaption(calendarMonth)).c_str());
    InvalidateRect(dropdown,nullptr,FALSE);
}

void App::drawCalendar(HDC dc,RECT area) {
    using namespace std::chrono;
    const auto c=palette();
    const auto today=localDate();
    const auto weekStart=firstWeekday();
    const sys_days monthStart{calendarMonth/1};
    const auto offset=(weekday{monthStart}.c_encoding()+7-weekStart)%7;
    const auto first=monthStart-days{offset};
    constexpr std::array<std::wstring_view,7> weekdays{L"日",L"月",L"火",L"水",L"木",L"金",L"土"};

    drawPanelTitle(dc,monthCaption(calendarMonth),area.right-p(92));
    const int left=p(ui::panelInset),span=std::max(0,width(area)-2*left);
    const auto gridCell=[&](int column,int row){
        const int y=row<0?p(58):p(87+row*27);
        return RECT{left+span*column/7,y,left+span*(column+1)/7,y+p(25)};
    };
    const auto centered=[&](std::wstring_view text,RECT cell,HFONT face,COLORREF ink){
        ui::label(dc,text,cell,face,ink,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    };
    for(int column=0;column<7;++column)
        centered(weekdays[(weekStart+column)%7],gridCell(column,-1),smallFont,c.quiet);

    // Leave room for the glass background to vary with the wallpaper.
    const auto adjacentInk=ui::readable(c.quiet,c.text,c.base,5.0);
    for(int daySlot=0;daySlot<42;++daySlot){
        const year_month_day date{first+days{daySlot}};
        auto cell=gridCell(daySlot%7,daySlot/7);
        const bool current=date==today;
        if(current){
            const int center=(cell.left+cell.right)/2;
            const int size=height(cell);
            ui::card(dc,symbolAt(center-size/2,cell.top,size),size/2,c.accent);
        }
        const auto ink=current?(lightTheme()?c.card:c.base):date.month()==calendarMonth.month()?c.text:adjacentInk;
        centered(std::to_wstring(unsigned(date.day())),cell,current?bold:font,ink);
    }
    if(!additionalClockCount())return;
    ui::fill(dc,{left,p(294),area.right-left,p(294)+1},c.line);
    int y=302;
    for(const auto& entry:additionalClocks){
        if(entry.time.empty())continue;
        const int right=area.right-left;
        ui::label(dc,entry.name,{left,p(y),right-p(68),p(y+24)},font,c.text,
            DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        ui::label(dc,entry.time,{right-p(62),p(y),right,p(y+24)},mono,c.text,DT_SINGLELINE|DT_VCENTER|DT_RIGHT);
        y+=25;
    }
}
} // namespace dx
