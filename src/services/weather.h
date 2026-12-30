#pragma once
#include "core/common.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>

namespace dx {
enum class WeatherCondition { clear,partlyCloudy,cloudy,rain,snow,storm,fog };

inline std::optional<WeatherCondition> weatherCondition(std::optional<int> code) {
    if(!code)return {};
    switch(*code){
    case 0:case 1:return WeatherCondition::clear;
    case 2:return WeatherCondition::partlyCloudy;
    case 3:return WeatherCondition::cloudy;
    case 45:case 48:return WeatherCondition::fog;
    case 51:case 53:case 55:case 56:case 57:case 61:case 63:case 65:case 66:case 67:
    case 80:case 81:case 82:return WeatherCondition::rain;
    case 71:case 73:case 75:case 77:case 85:case 86:return WeatherCondition::snow;
    case 95:case 96:case 99:return WeatherCondition::storm;
    default:return {};
    }
}

// The name of the day of a date of the forecast, as 2026-12-29.
inline std::wstring_view weatherWeekday(const std::wstring& date) {
    using namespace std::chrono;
    unsigned y{},m{},d{};
    if(swscanf_s(date.c_str(),L"%u-%u-%u",&y,&m,&d)!=3)return L"—";
    const auto day=year{static_cast<int>(y)}/m/d;
    if(!day.ok())return L"—";
    constexpr std::array names{L"日",L"月",L"火",L"水",L"木",L"金",L"土"};
    return names[weekday{sys_days{day}}.c_encoding()];
}

// The query for a place on the earth. Empty for anything else, which the service should not have sent.
inline std::wstring weatherQuery(double latitude, double longitude) {
    if(!(std::abs(latitude)<=90)||!(std::abs(longitude)<=180))return {}; // Also when one is not a number.
    wchar_t query[64]{};
    swprintf_s(query,L"latitude=%.5f&longitude=%.5f",latitude,longitude);
    return query;
}
// A number of the forecast. Empty for one that no place on the earth can have.
inline std::optional<int> weatherNumber(double value) {
    if(!(std::abs(value)<100000))return {};
    return static_cast<int>(std::lround(value));
}

struct WeatherReading {
    std::optional<int> temperature, code, rain;
    std::optional<bool> daylight;
};
struct HourlyWeather {
    std::wstring time;
    WeatherReading reading;
};
struct DailyWeather {
    std::wstring date;
    std::optional<int> high, low, code, rain;
};
struct Forecast {
    std::wstring place, current, updated, condition;
    WeatherReading observation;
    std::vector<HourlyWeather> hours;
    std::vector<DailyWeather> days;
    bool stale{}, busy{};
    bool notFound{}; // The last request reached the service, which knows no place of the name.
    long long fetched{}; // When the values were received, in seconds since 1970.
};
inline std::wstring_view weatherTrimmed(std::wstring_view text) {
    constexpr std::wstring_view spaces=L" \u3000";
    const auto from=text.find_first_not_of(spaces);
    return from==std::wstring_view::npos?std::wstring_view{}:text.substr(from,text.find_last_not_of(spaces)-from+1);
}
inline bool weatherPrefecture(std::wstring_view word) {
    static constexpr std::wstring_view prefectures[]{L"北海道",L"青森県",L"岩手県",L"宮城県",L"秋田県",L"山形県",L"福島県",
        L"茨城県",L"栃木県",L"群馬県",L"埼玉県",L"千葉県",L"東京都",L"神奈川県",L"新潟県",L"富山県",L"石川県",L"福井県",
        L"山梨県",L"長野県",L"岐阜県",L"静岡県",L"愛知県",L"三重県",L"滋賀県",L"京都府",L"大阪府",L"兵庫県",L"奈良県",
        L"和歌山県",L"鳥取県",L"島根県",L"岡山県",L"広島県",L"山口県",L"徳島県",L"香川県",L"愛媛県",L"高知県",L"福岡県",
        L"佐賀県",L"長崎県",L"熊本県",L"大分県",L"宮崎県",L"鹿児島県",L"沖縄県"};
    return std::find(std::begin(prefectures),std::end(prefectures),word)!=std::end(prefectures);
}
// The name to search and the prefecture written after or before it, as in "横浜 青森県". Both are parts of `city`.
struct WeatherCityName { std::wstring_view name,region; };
inline WeatherCityName weatherCityName(std::wstring_view city) {
    constexpr std::wstring_view spaces=L" \u3000";
    const auto name=weatherTrimmed(city);
    if(const auto gap=name.find_last_of(spaces);gap!=std::wstring_view::npos&&weatherPrefecture(name.substr(gap+1)))
        return {weatherTrimmed(name.substr(0,gap)),name.substr(gap+1)};
    if(const auto gap=name.find_first_of(spaces);gap!=std::wstring_view::npos&&weatherPrefecture(name.substr(0,gap)))
        return {weatherTrimmed(name.substr(gap+1)),name.substr(0,gap)};
    return {name,{}};
}
// What to write instead of a name that was not found, short enough for one line of the panel. The user is not asked
// to cut the name: without its 市 or the like it can be listed as a place in another prefecture.
inline const wchar_t* weatherNotFoundHint(std::wstring_view city) {
    return weatherCityName(city).region.empty()?
        L"見つかりません。「中野市 長野県」のように都道府県を添えてください。":
        L"見つかりません。近くの大きな市の名前を入力してください。";
}
// How long to wait after a request that gave no forecast, in milliseconds. A name that the service does not know
// stays unknown, so it is asked as seldom as a forecast is renewed. Each failure in a row to get an answer doubles
// the wait.
constexpr unsigned long long weatherRenewal=1200000;
inline unsigned long long weatherRetryDelay(bool notFound,unsigned failures) {
    return notFound?weatherRenewal:30000ULL*(1ULL<<failures);
}
class Weather {
public:
    struct Data;
    explicit Weather(HWND owner);
    ~Weather();
    void update(const std::wstring& city, bool force = false);
    Forecast values() const;
private:
    std::shared_ptr<Data> data_;
};
}
