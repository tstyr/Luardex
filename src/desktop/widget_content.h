#pragma once
#include "desktop/widget_stack.h"
#include "services/weather.h"
#include <deque>
#include <memory>
#include <optional>

// What a built-in widget says, for the size it has: only what is shown there, so that it is not drawn again for the rest.
namespace dx {
// A decoded 32-bit ARGB image kept beside the widget content so redraws never decode the cover again.
struct WidgetImage {
    int width{},height{};
    std::vector<DWORD> pixels;
};
using WidgetLines=std::vector<std::wstring>;
struct WidgetContent {
    // The standard size: the clock has the time, the date and the seven days of the week, the others one text.
    // Otherwise the clock has the time, the day and its name, then those seven days where the week is shown; the
    // weather has the place, the temperature, the condition and the range of today; the others have CPU and RAM.
    WidgetLines lines;
    std::vector<std::array<std::wstring,3>> hours,days; // When, the condition in a word, the temperature.
    int first{},length{},today{};                       // The month: the column of its first day, and its days.
    std::vector<int> levels,history;                    // CPU and RAM, and the CPU before, in percent; -1 is unknown.
    int dayOfWeek{-1};                                  // Today's column in the week, from Sunday; -1 marks none.
    // The weather as it is drawn, beside the words above: of now, then of each of the hours and days.
    struct Sign {
        std::optional<WeatherCondition> condition;
        bool night{};
        bool operator==(const Sign&) const=default;
    };
    struct Range {
        std::optional<int> low,high;
        bool operator==(const Range&) const=default;
    };
    struct Media {
        bool active{},playing{},hasTimeline{};
        bool canPrevious{},canToggle{},canNext{};
        bool leftAlign{},cover{};
        double progress{};
        std::wstring elapsed,duration,album,source;
        unsigned long long artId{};
        std::shared_ptr<const WidgetImage> art;
        bool operator==(const Media& other) const {
            return active==other.active&&playing==other.playing&&hasTimeline==other.hasTimeline&&
                canPrevious==other.canPrevious&&canToggle==other.canToggle&&canNext==other.canNext&&
                leftAlign==other.leftAlign&&cover==other.cover&&progress==other.progress&&elapsed==other.elapsed&&
                duration==other.duration&&album==other.album&&source==other.source&&artId==other.artId;
        }
    };
    Sign sky;
    std::vector<Sign> hourSigns,daySigns;
    std::array<std::wstring,3> brief;                   // The standard weather in parts: temperature, condition, place.
    std::vector<Range> ranges;                          // Of the days, which are drawn within the lowest and the highest of all.
    std::optional<Media> media;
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
    if(size!=WidgetSize::compact)result.dayOfWeek=now.wDayOfWeek;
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
inline WidgetContent::Sign weatherSign(const WeatherReading& reading) {
    return {weatherCondition(reading.code),!reading.daylight.value_or(true)};
}
inline constexpr size_t widgetHours=6,widgetDays=5;
inline WidgetContent weatherContent(WidgetSize size,const Forecast& forecast) {
    WidgetContent result;
    const auto& now=forecast.observation;
    if(!forecast.current.empty())result.sky=weatherSign(now);
    if(size==WidgetSize::standard){
        result.lines={forecast.current.empty()?L"未取得":forecast.current};
        if(result.sky.condition&&now.temperature)result.brief={weatherDegrees(now.temperature),forecast.condition,forecast.place};
        return result;
    }
    const bool known=!forecast.current.empty();
    result.lines={known&&!forecast.place.empty()?forecast.place:L"天気",weatherDegrees(now.temperature),
        !known?L"未取得":forecast.condition,{}};
    if(!forecast.days.empty()&&(forecast.days[0].high||forecast.days[0].low))
        result.lines[3]=L"最高 "+weatherDegrees(forecast.days[0].high)+L"  最低 "+weatherDegrees(forecast.days[0].low);
    if(size==WidgetSize::compact)return result;
    for(size_t i=0;i<std::min(widgetHours,forecast.hours.size());++i){
        const auto& hour=forecast.hours[i];
        result.hours.push_back({hour.time,weatherWord(hour.reading.code),weatherDegrees(hour.reading.temperature)});
        result.hourSigns.push_back(weatherSign(hour.reading));
    }
    if(size==WidgetSize::large)for(size_t i=0;i<std::min(widgetDays,forecast.days.size());++i){
        const auto& day=forecast.days[i];
        result.days.push_back({(day.date.size()==10?day.date.substr(8):day.date)+L" ("+std::wstring(weatherWeekday(day.date))+L")",
            weatherWord(day.code),weatherDegrees(day.high)+L" / "+weatherDegrees(day.low)});
        result.daySigns.push_back({weatherCondition(day.code),false}); // A day is drawn as one.
        result.ranges.push_back({day.low,day.high});
    }
    return result;
}

inline std::wstring percentText(int value){return value<0?L"—":std::to_wstring(value)+L"%";}
inline constexpr size_t widgetWideHistory=49,widgetLargeHistory=90; // As the measuring keeps it.
inline WidgetContent statsContent(WidgetSize size,int cpu,int ram,const std::deque<int>& history) {
    WidgetContent result;
    result.levels={cpu,ram};
    if(size==WidgetSize::standard){
        result.lines={L"CPU "+percentText(cpu)+L"   RAM "+percentText(ram)};
        return result;
    }
    result.lines={percentText(cpu),percentText(ram)};
    if(size==WidgetSize::compact)return result;
    const auto shown=size==WidgetSize::wide?std::min(widgetWideHistory,history.size()):history.size();
    result.history.assign(history.end()-static_cast<std::ptrdiff_t>(shown),history.end());
    return result;
}

inline std::wstring mediaWidgetTime(long long seconds) {
    seconds=std::max(0LL,seconds);
    const auto two=[](long long value){return (value<10?L"0":L"")+std::to_wstring(value);};
    if(seconds>=3600)return std::to_wstring(seconds/3600)+L':'+two(seconds/60%60)+L':'+two(seconds%60);
    return std::to_wstring(seconds/60)+L':'+two(seconds%60);
}
struct MediaWidgetInput {
    bool active{},playing{},hasTimeline{};
    bool canPrevious{},canToggle{},canNext{};
    bool leftAlign{},showAlbum{},cover{};
    long long position{},length{}; // 100ns ticks, as NowPlaying.
    std::wstring title,artist,album,source;
    unsigned long long artId{};
    std::shared_ptr<const WidgetImage> art;
};
inline WidgetContent mediaContent(WidgetSize size,const MediaWidgetInput& input) {
    WidgetContent result;
    WidgetContent::Media info;
    info.active=input.active;
    info.leftAlign=input.leftAlign;
    info.cover=input.cover;
    if(!input.active){
        result.lines={L"再生中のメディアなし",L"音楽や動画を再生すると表示します"};
        result.media=std::move(info);
        return result;
    }
    info.playing=input.playing;
    info.canPrevious=input.canPrevious;
    info.canToggle=input.canToggle;
    info.canNext=input.canNext;
    info.album=input.showAlbum?input.album:std::wstring{};
    info.source=input.source;
    if(input.hasTimeline&&input.length>0){
        const long long totalSec=std::max(1LL,input.length/10000000LL);
        const long long posSec=std::clamp(input.position/10000000LL,0LL,totalSec);
        info.hasTimeline=true;
        info.progress=static_cast<double>(posSec)/static_cast<double>(totalSec);
        if(size!=WidgetSize::compact){
            info.elapsed=mediaWidgetTime(posSec);
            info.duration=mediaWidgetTime(totalSec);
        }
    }
    if(input.art&&input.art->width>0&&input.art->height>0&&
        input.art->pixels.size()==static_cast<size_t>(input.art->width)*static_cast<size_t>(input.art->height)){
        info.artId=input.artId;
        info.art=input.art;
    }
    result.lines={input.title.empty()?L"（タイトルなし）":input.title,input.artist};
    result.media=std::move(info);
    return result;
}
}
