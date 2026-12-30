#pragma once
#include "desktop/widget_stack.h"
#include "services/weather.h"
#include <deque>

// What a built-in widget says, for the size it has: only what is shown there, so that it is not drawn again for the rest.
namespace dx {
using WidgetLines=std::vector<std::wstring>;
struct WidgetContent {
    // The standard size: the clock has the time, the date and the seven days of the week, the others one text.
    // Otherwise the clock has the time, the day and its name, then those seven days where the week is shown; the
    // weather has the place, the temperature, the condition and the range of today; the others have CPU and RAM.
    WidgetLines lines;
    std::vector<std::array<std::wstring,3>> hours,days; // When, the condition in a word, the temperature.
    int first{},length{},today{};                       // The month: the column of its first day, and its days.
    std::vector<int> levels,history;                    // CPU and RAM, and the CPU before, in percent; -1 is unknown.
    bool operator==(const WidgetContent&) const=default;
};

inline std::wstring widgetDateText(const SYSTEMTIME& now,const wchar_t* format,DWORD flags=0) {
    wchar_t text[128]{};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT,flags,&now,format,text,static_cast<int>(std::size(text)),nullptr);
    return text;
}
inline int widgetMonthLength(const SYSTEMTIME& now) {
    SYSTEMTIME check=now;
    for(check.wDay=31;check.wDay>28;--check.wDay)if(FILETIME value{};SystemTimeToFileTime(&check,&value))break;
    return check.wDay;
}
inline WidgetContent clockContent(WidgetSize size,const SYSTEMTIME& now) {
    WidgetContent result;
    wchar_t time[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,0,&now,L"HH':'mm",time,static_cast<int>(std::size(time)));
    result.lines.push_back(time);
    if(size==WidgetSize::standard)result.lines.push_back(widgetDateText(now,nullptr,DATE_LONGDATE));
    else{
        // DATE_MONTHDAY gives nothing for some languages, Japanese among them.
        wchar_t format[80]{};
        if(!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT,LOCALE_SMONTHDAY,format,static_cast<int>(std::size(format))))
            wcscpy_s(format,L"M/d");
        result.lines.push_back(widgetDateText(now,format));
        result.lines.push_back(widgetDateText(now,L"dddd"));
    }
    const int length=widgetMonthLength(now);
    if(size==WidgetSize::standard||size==WidgetSize::wide)for(int i=0;i<7;++i){
        // Those of another month are left out.
        const int day=static_cast<int>(now.wDay)-static_cast<int>(now.wDayOfWeek)+i;
        result.lines.push_back(day>=1&&day<=length?std::to_wstring(day):L"—");
    }
    if(size==WidgetSize::large){
        result.first=(static_cast<int>(now.wDayOfWeek)-(static_cast<int>(now.wDay)-1)%7+7)%7;
        result.length=length;
        result.today=now.wDay;
    }
    return result;
}

inline std::wstring weatherWord(std::optional<int> code) {
    const auto condition=weatherCondition(code);
    if(!condition)return L"—";
    switch(*condition){
    case WeatherCondition::clear:return L"晴";
    case WeatherCondition::partlyCloudy:
    case WeatherCondition::cloudy:return L"曇";
    case WeatherCondition::rain:return L"雨";
    case WeatherCondition::snow:return L"雪";
    case WeatherCondition::storm:return L"雷";
    default:return L"霧";
    }
}
inline std::wstring weatherDegrees(std::optional<int> value){return value?std::to_wstring(*value)+L"°":L"—";}
inline constexpr size_t widgetHours=6,widgetDays=5;
inline WidgetContent weatherContent(WidgetSize size,const Forecast& forecast) {
    WidgetContent result;
    if(size==WidgetSize::standard){
        result.lines={forecast.current.empty()?L"未取得":forecast.current};
        return result;
    }
    const auto& now=forecast.observation;
    const bool known=!forecast.current.empty();
    result.lines={known&&!forecast.place.empty()?forecast.place:L"天気",weatherDegrees(now.temperature),
        !known?L"未取得":forecast.condition,{}};
    if(!forecast.days.empty()&&(forecast.days[0].high||forecast.days[0].low))
        result.lines[3]=L"最高 "+weatherDegrees(forecast.days[0].high)+L"  最低 "+weatherDegrees(forecast.days[0].low);
    if(size==WidgetSize::compact)return result;
    for(size_t i=0;i<std::min(widgetHours,forecast.hours.size());++i){
        const auto& hour=forecast.hours[i];
        result.hours.push_back({hour.time,weatherWord(hour.reading.code),weatherDegrees(hour.reading.temperature)});
    }
    if(size==WidgetSize::large)for(size_t i=0;i<std::min(widgetDays,forecast.days.size());++i){
        const auto& day=forecast.days[i];
        result.days.push_back({(day.date.size()==10?day.date.substr(8):day.date)+L" ("+std::wstring(weatherWeekday(day.date))+L")",
            weatherWord(day.code),weatherDegrees(day.high)+L" / "+weatherDegrees(day.low)});
    }
    return result;
}

inline std::wstring percentText(int value){return value<0?L"—":std::to_wstring(value)+L"%";}
inline constexpr size_t widgetWideHistory=49;
inline WidgetContent statsContent(WidgetSize size,int cpu,int ram,const std::deque<int>& history) {
    WidgetContent result;
    if(size==WidgetSize::standard){
        result.lines={L"CPU "+percentText(cpu)+L"   RAM "+percentText(ram)};
        return result;
    }
    result.levels={cpu,ram};
    result.lines={percentText(cpu),percentText(ram)};
    if(size==WidgetSize::compact)return result;
    const auto shown=size==WidgetSize::wide?std::min(widgetWideHistory,history.size()):history.size();
    result.history.assign(history.end()-static_cast<std::ptrdiff_t>(shown),history.end());
    return result;
}
}
