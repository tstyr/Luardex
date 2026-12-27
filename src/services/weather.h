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
// What to write instead of a name that was not found. A city written with 市 and the like can be listed without it.
inline const wchar_t* weatherNotFoundHint(std::wstring_view city) {
    return !city.empty()&&std::wstring_view(L"市区町村").find(city.back())!=std::wstring_view::npos?
        L"見つかりません。「市」「区」などを外して入力してください。":
        L"見つかりません。「東京都」「大阪市」のように入力してください。";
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
