#pragma once
// The settings and events of a plugin as C++ values, in place of reading their JSON by hand. What is missing or
// has another type becomes the default, so a callback never fails over it and a newer host may send more.
#include "luardex_plugin.h"
#include <cmath>
#include <cstdint>
#include <optional>

namespace luardex {
namespace data {
using winrt::Windows::Data::Json::JsonValueType;
inline bool holds(const JsonObject& object, std::wstring_view key, JsonValueType type) {
    const winrt::hstring name(key);
    return object && object.HasKey(name) && object.GetNamedValue(name).ValueType() == type;
}
inline bool flag(const JsonObject& object, std::wstring_view key, bool otherwise = false) {
    return holds(object, key, JsonValueType::Boolean) ? object.GetNamedBoolean(winrt::hstring(key)) : otherwise;
}
inline std::wstring text(const JsonObject& object, std::wstring_view key, std::wstring_view otherwise = {}) {
    return holds(object, key, JsonValueType::String) ? std::wstring(object.GetNamedString(winrt::hstring(key)))
        : std::wstring(otherwise);
}
inline double number(const JsonObject& object, std::wstring_view key, double otherwise = 0) {
    return holds(object, key, JsonValueType::Number) ? object.GetNamedNumber(winrt::hstring(key)) : otherwise;
}
inline int whole(const JsonObject& object, std::wstring_view key, int otherwise = 0) {
    const double value = number(object, key, otherwise);
    return value >= -2147483648.0 && value <= 2147483647.0 ? static_cast<int>(std::lround(value)) : otherwise;
}
}

// The values of the settings that the manifest declares, by key: those of the plugin, which arrive as the event
// "settings.changed", or those of one widget, which widget() is given.
class Settings {
public:
    Settings() = default;
    explicit Settings(const JsonObject& sent) {
        if (data::holds(sent, L"values", data::JsonValueType::Object)) values_ = sent.GetNamedObject(L"values");
    }
    bool has(std::wstring_view key) const { return values_ && values_.HasKey(winrt::hstring(key)); }
    bool flag(std::wstring_view key, bool otherwise = false) const { return data::flag(values_, key, otherwise); }
    std::wstring text(std::wstring_view key, std::wstring_view otherwise = {}) const { return data::text(values_, key, otherwise); }
    double number(std::wstring_view key, double otherwise = 0) const { return data::number(values_, key, otherwise); }
    int whole(std::wstring_view key, int otherwise = 0) const { return data::whole(values_, key, otherwise); }

private:
    JsonObject values_{nullptr};
};

// theme.changed, with the permission events:theme.
struct Theme {
    bool light{}, highContrast{};
    COLORREF accent{};
};
// media.changed, with events:media. The texts are empty where nothing plays.
struct Media {
    enum class State { none, paused, playing };
    State state{};
    std::wstring title, artist;
};
// window.foreground, with events:window: the file name of the program in front, empty where it is not known.
struct Foreground {
    std::wstring app;
};
// power.changed, with events:power.
struct Power {
    enum class Source { unknown, ac, battery };
    Source source{};
    std::optional<int> percent; // Of the battery, where there is one.
    std::uint64_t resumes{};    // Returns from sleep since Luardex started.
};
// display.changed, with events:display: the number of screens, and the pixels and percent of the primary one.
struct Display {
    int count{}, width{}, height{}, scale{};
};
// network.changed, with events:network.
struct Network {
    enum class Reach { unknown, none, local, constrained, internet };
    Reach reach{};
    bool metered{};
};
// apps.changed, with events:apps: the file names of the programs that have a window.
struct Apps {
    std::vector<std::wstring> names;
};
// weather.changed, with events:weather: the forecast the application shows for the city set there.
// Temperatures are Celsius and codes are WMO weather codes.
struct Weather {
    struct Day {
        std::wstring date; // YYYY-MM-DD at the city.
        std::optional<int> high, low, code;
    };
    struct Hour {
        std::wstring time; // HH:MM at the city.
        std::optional<int> temperature, code;
    };
    bool available{}, stale{}; // stale: the application could not renew it.
    std::wstring city;         // Tells roughly where the user is.
    std::wstring updated;      // YYYY-MM-DD HH:MM of the reading, at the city.
    std::int64_t fetched{};    // When it was received, in seconds since 1970 (UTC); 0 where not told.
    std::optional<int> temperature, code;
    std::vector<Day> days;     // At most 7, today first.
    std::vector<Hour> hours;   // At most 8, the hours to come.
    bool notFound{};          // No matching place. Older hosts omit this flag.
};

inline Theme readTheme(const JsonObject& sent) {
    return {data::flag(sent, L"light"), data::flag(sent, L"highContrast"),
        wire::color(data::text(sent, L"accent")).value_or(COLORREF{})};
}
inline Media readMedia(const JsonObject& sent) {
    const auto state = data::text(sent, L"state");
    return {state == L"playing" ? Media::State::playing : state == L"paused" ? Media::State::paused : Media::State::none,
        data::text(sent, L"title"), data::text(sent, L"artist")};
}
inline Foreground readForeground(const JsonObject& sent) { return {data::text(sent, L"app")}; }
inline Power readPower(const JsonObject& sent) {
    const auto source = data::text(sent, L"source");
    Power power;
    power.source = source == L"ac" ? Power::Source::ac : source == L"battery" ? Power::Source::battery : Power::Source::unknown;
    if (const int percent = data::whole(sent, L"percent", -1); percent >= 0) power.percent = percent;
    if (const double resumes = data::number(sent, L"resumes"); resumes > 0 && resumes < 9007199254740992.0)
        power.resumes = static_cast<std::uint64_t>(resumes);
    return power;
}
inline Display readDisplay(const JsonObject& sent) {
    return {data::whole(sent, L"count"), data::whole(sent, L"width"), data::whole(sent, L"height"), data::whole(sent, L"scale")};
}
inline Network readNetwork(const JsonObject& sent) {
    const auto reach = data::text(sent, L"connectivity");
    return {reach == L"internet" ? Network::Reach::internet : reach == L"constrained" ? Network::Reach::constrained :
        reach == L"local" ? Network::Reach::local : reach == L"none" ? Network::Reach::none : Network::Reach::unknown,
        data::flag(sent, L"metered")};
}
inline Apps readApps(const JsonObject& sent) {
    Apps apps;
    if (data::holds(sent, L"apps", data::JsonValueType::Array))
        for (const auto& name : sent.GetNamedArray(L"apps"))
            if (name.ValueType() == data::JsonValueType::String) apps.names.emplace_back(name.GetString());
    return apps;
}
inline Weather readWeather(const JsonObject& sent) {
    const auto known = [](const JsonObject& object, std::wstring_view key) -> std::optional<int> {
        if (!data::holds(object, key, data::JsonValueType::Number)) return std::nullopt;
        return data::whole(object, key);
    };
    const auto each = [&](std::wstring_view key, const auto& read) {
        if (data::holds(sent, key, data::JsonValueType::Array))
            for (const auto& value : sent.GetNamedArray(winrt::hstring(key)))
                if (value.ValueType() == data::JsonValueType::Object) read(value.GetObject());
    };
    Weather weather;
    weather.available = data::flag(sent, L"available");
    weather.notFound = !weather.available && data::flag(sent, L"notFound");
    weather.stale = data::flag(sent, L"stale");
    weather.city = data::text(sent, L"city");
    weather.updated = data::text(sent, L"updated");
    if (const double fetched = data::number(sent, L"fetched"); fetched > 0 && fetched < 9007199254740992.0)
        weather.fetched = static_cast<std::int64_t>(fetched);
    weather.temperature = known(sent, L"temperature");
    weather.code = known(sent, L"code");
    each(L"days", [&](const JsonObject& day) {
        weather.days.push_back({data::text(day, L"date"), known(day, L"high"), known(day, L"low"), known(day, L"code")});
    });
    each(L"hours", [&](const JsonObject& hour) {
        weather.hours.push_back({data::text(hour, L"time"), known(hour, L"temperature"), known(hour, L"code")});
    });
    return weather;
}

// One function for each event, in place of comparing names in Plugin::event:
//   plugin.event = luardex::onEvents({.settings = [&](const luardex::Settings& values) { ... },
//                                     .theme = [&](const luardex::Theme& now) { ... }});
// They are named in the order of Events, as C++ demands, and what is left out is ignored. A function that needs a redraw calls invalidate() itself; the host draws again on
// its own after settings and theme.
struct Events {
    std::function<void(const Settings& values)> settings;
    std::function<void(const Theme& now)> theme;
    std::function<void(const Media& now)> media;
    std::function<void(const Foreground& now)> foreground;
    std::function<void(const Power& now)> power;
    std::function<void(const Display& now)> display;
    std::function<void(const Network& now)> network;
    std::function<void(const Apps& now)> apps;
    std::function<void(const Weather& now)> weather;
    std::function<void(std::wstring_view name, const JsonObject& sent)> other; // Of a host newer than this SDK.
};
inline std::function<void(std::wstring_view, const JsonObject&)> onEvents(Events events) {
    return [events = std::move(events)](std::wstring_view name, const JsonObject& sent) {
        const auto give = [&](const auto& wanted, const auto& read) {
            if (wanted) wanted(read(sent));
        };
        if (name == settingsChanged) give(events.settings, [](const JsonObject& values) { return Settings(values); });
        else if (name == themeChanged) give(events.theme, readTheme);
        else if (name == mediaChanged) give(events.media, readMedia);
        else if (name == windowForeground) give(events.foreground, readForeground);
        else if (name == powerChanged) give(events.power, readPower);
        else if (name == displayChanged) give(events.display, readDisplay);
        else if (name == networkChanged) give(events.network, readNetwork);
        else if (name == appsChanged) give(events.apps, readApps);
        else if (name == weatherChanged) give(events.weather, readWeather);
        else if (events.other) events.other(name, sent);
    };
}
}
