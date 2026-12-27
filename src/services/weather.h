#pragma once
#include "core/common.h"
#include <cmath>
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
// The name to search and the prefecture written after or before it, as in "横浜 青森県". Both are parts of `city`.
struct WeatherCityName { std::wstring_view name,region; };
inline WeatherCityName weatherCityName(std::wstring_view city) {
    constexpr std::wstring_view spaces=L" \u3000";
    const auto prefecture=[](std::wstring_view word){
        return word==L"北海道"||(word.size()>2&&std::wstring_view(L"都府県").find(word.back())!=std::wstring_view::npos);
    };
    const auto name=weatherTrimmed(city);
    if(const auto gap=name.find_last_of(spaces);gap!=std::wstring_view::npos&&prefecture(name.substr(gap+1)))
        return {weatherTrimmed(name.substr(0,gap)),name.substr(gap+1)};
    if(const auto gap=name.find_first_of(spaces);gap!=std::wstring_view::npos&&prefecture(name.substr(0,gap)))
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
