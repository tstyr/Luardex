#pragma once
// What the clock widget shows in the room it has, and the time of another city. No clock is read here: the
// moment, the room and the long form of the date are handed in, so that CTest can set them.
#include "luardex_plugin.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace clockface {
// The heights of the host's parts in DIP, taken generously: what does not fit in a widget is cut off.
inline constexpr int labelLine = 18, textLine = 21, titleLine = 29, gap = 8;
inline constexpr int weekRows = 2 * 26, weekColumn = 24; // The names of the days over their numbers.

// The width of one line in a font of this size, as generous as the widest face the settings offer. A Japanese
// character counts a little more than the size, for the fonts that round up at 125 and 175%.
inline int textWidth(std::wstring_view text, int size) {
    int hundredths = 0;
    for (const wchar_t c : text)
        hundredths += c >= 0x2000 ? 106 : c == L' ' || c == L':' || c == L'.' ? 40 :
            c == L'M' || c == L'W' || c == L'm' || c == L'%' ? 115 : 68;
    return (hundredths * size + 99) / 100;
}

// The names a user can type for a city, and the Windows time zone each stands for. Windows holds the offsets
// and the rules of summer time. A city is listed only while the zone of its neighbours is also its own:
// Vancouver is left out, as its province no longer changes its clocks and the Pacific zone still does.
inline constexpr std::array<std::pair<std::wstring_view, std::wstring_view>, 33> knownCities{{
    {L"東京", L"Tokyo Standard Time"}, {L"ソウル", L"Korea Standard Time"}, {L"北京", L"China Standard Time"},
    {L"上海", L"China Standard Time"}, {L"香港", L"China Standard Time"}, {L"台北", L"Taipei Standard Time"},
    {L"シンガポール", L"Singapore Standard Time"}, {L"バンコク", L"SE Asia Standard Time"},
    {L"ジャカルタ", L"SE Asia Standard Time"}, {L"デリー", L"India Standard Time"},
    {L"ドバイ", L"Arabian Standard Time"}, {L"モスクワ", L"Russian Standard Time"}, {L"カイロ", L"Egypt Standard Time"},
    {L"ロンドン", L"GMT Standard Time"}, {L"パリ", L"Romance Standard Time"}, {L"マドリード", L"Romance Standard Time"},
    {L"ベルリン", L"W. Europe Standard Time"}, {L"ローマ", L"W. Europe Standard Time"},
    {L"アムステルダム", L"W. Europe Standard Time"}, {L"ニューヨーク", L"Eastern Standard Time"},
    {L"ワシントン", L"Eastern Standard Time"}, {L"トロント", L"Eastern Standard Time"},
    {L"シカゴ", L"Central Standard Time"}, {L"デンバー", L"Mountain Standard Time"},
    {L"ロサンゼルス", L"Pacific Standard Time"}, {L"サンフランシスコ", L"Pacific Standard Time"},
    {L"シアトル", L"Pacific Standard Time"},
    {L"ホノルル", L"Hawaiian Standard Time"}, {L"サンパウロ", L"E. South America Standard Time"},
    {L"シドニー", L"AUS Eastern Standard Time"}, {L"メルボルン", L"AUS Eastern Standard Time"},
    {L"オークランド", L"New Zealand Standard Time"}, {L"UTC", L"UTC"},
}};

// The time zone of a name of the list above, or of a Windows time zone ID such as "Central Europe Standard Time".
inline std::optional<DYNAMIC_TIME_ZONE_INFORMATION> findZone(std::wstring_view name) {
    for (const auto& [city, key] : knownCities)
        if (city == name) {
            name = key;
            break;
        }
    DYNAMIC_TIME_ZONE_INFORMATION zone{};
    for (DWORD index = 0; EnumDynamicTimeZoneInformation(index, &zone) == ERROR_SUCCESS; ++index)
        if (CompareStringOrdinal(zone.TimeZoneKeyName, -1, name.data(), static_cast<int>(name.size()), TRUE) == CSTR_EQUAL)
            return zone;
    return std::nullopt;
}

// Days since 1970-01-01 of a date of the calendar in use now.
inline long long dayNumber(int year, int month, int day) {
    year -= month <= 2;
    const int era = (year >= 0 ? year : year - 399) / 400;
    const int ofEra = year - era * 400;
    const int ofYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    return static_cast<long long>(era) * 146097 + ofEra * 365 + ofEra / 4 - ofEra / 100 + ofYear - 719468;
}
// 0 is Sunday.
inline int weekday(long long days) { return static_cast<int>(((days + 4) % 7 + 7) % 7); }
inline int dayOfMonth(long long days) {
    days += 719468;
    const long long era = (days >= 0 ? days : days - 146096) / 146097;
    const int ofEra = static_cast<int>(days - era * 146097);
    const int ofEraYear = (ofEra - ofEra / 1460 + ofEra / 36524 - ofEra / 146096) / 365;
    const int ofYear = ofEra - (365 * ofEraYear + ofEraYear / 4 - ofEraYear / 100);
    const int month = (5 * ofYear + 2) / 153;
    return ofYear - (153 * month + 2) / 5 + 1;
}

struct CityClock {
    SYSTEMTIME time{};
    int ahead = 0; // Minutes ahead of the clock here.
    int days = 0;  // -1: it is still yesterday there.
};
// utc and here are the same moment.
inline std::optional<CityClock> cityClock(const SYSTEMTIME& utc, const SYSTEMTIME& here,
    const DYNAMIC_TIME_ZONE_INFORMATION& zone) {
    CityClock there;
    if (!SystemTimeToTzSpecificLocalTimeEx(&zone, &utc, &there.time)) return std::nullopt;
    const auto days = [](const SYSTEMTIME& time) { return dayNumber(time.wYear, time.wMonth, time.wDay); };
    const auto minutes = [&](const SYSTEMTIME& time) { return days(time) * 1440 + time.wHour * 60 + time.wMinute; };
    there.ahead = static_cast<int>(minutes(there.time) - minutes(here));
    there.days = static_cast<int>(days(there.time) - days(here));
    return there;
}

// The width of the padding under the parts of a widget. What reaches into it is still drawn.
inline constexpr int below = 14;
// The declared width, from which the date is written out as the clock always did, wrapping when it must.
inline constexpr int fullDateWidth = 212;

// The width of a written out date in the small font, closer than textWidth() to what the widest face needs:
// a date in Latin letters is much narrower than as many digits.
inline int dateWidth(std::wstring_view text) {
    int hundredths = 0;
    for (const wchar_t c : text)
        hundredths += c >= 0x2000 ? 106 : c == L'i' || c == L'j' || c == L'l' || c == L'I' || c == L' ' ||
            c == L',' || c == L'.' || c == L':' ? 36 : c == L'f' || c == L'r' || c == L't' ? 42 :
            c == L'-' || c == L'/' ? 46 : c == L'm' || c == L'M' ? 96 : c == L'w' ? 84 : c == L'W' ? 100 :
            c >= L'0' && c <= L'9' ? 68 : c >= L'A' && c <= L'Z' ? 76 : 63;
    return (hundredths * 12 + 99) / 100;
}

struct City {
    std::wstring name; // As typed; empty: none.
    std::optional<DYNAMIC_TIME_ZONE_INFORMATION> zone;
};
struct Options {
    bool seconds = false, hour24 = true, date = true;
    bool detail = true; // The week, where the widget is large enough.
    std::vector<City> cities;
};
struct Face {
    luardex::View view;
    bool seconds = false; // Whether they are shown, so the clock has to be drawn every second.
};

inline std::wstring two(int value) { return (value < 10 ? L"0" : L"") + std::to_wstring(value); }
inline std::wstring timeText(const SYSTEMTIME& time, bool hour24, bool seconds) {
    const int hour = hour24 ? time.wHour : (time.wHour % 12 ? time.wHour % 12 : 12);
    auto text = two(hour) + L":" + two(time.wMinute);
    if (seconds) text += L":" + two(time.wSecond);
    return text;
}
inline const wchar_t* halfDay(const SYSTEMTIME& time) { return time.wHour < 12 ? L"午前" : L"午後"; }
inline const wchar_t* dayName(int weekday) {
    constexpr std::array names{L"日", L"月", L"火", L"水", L"木", L"金", L"土"};
    return names[static_cast<size_t>(weekday)];
}

// Cut to this many units, not between the two halves of one character.
inline std::wstring cut(std::wstring_view text, size_t units) {
    if (text.size() <= units) return std::wstring(text);
    if (units && text[units - 1] >= 0xD800 && text[units - 1] <= 0xDBFF) --units;
    return std::wstring(text.substr(0, units));
}

// The line of another city: its name and time, and where there is room the day and the difference.
inline std::wstring cityLine(const City& city, const std::optional<CityClock>& there, bool hour24, int width) {
    const auto fits = [width](const std::wstring& text) { return textWidth(text, 12) <= width; };
    std::wstring name = city.name;
    for (auto& c : name)
        if (c < 0x20 || c == 0x7F) c = L' ';
    if (!there) {
        const auto whole = name + L"：都市名が分かりません";
        return fits(whole) ? whole : L"都市名が不明";
    }
    const auto time = (hour24 ? std::wstring() : std::wstring(halfDay(there->time)) + L" ") +
        timeText(there->time, hour24, false);
    const std::wstring day = there->days < 0 ? L" 昨日" : there->days > 0 ? L" 明日" : L"";
    std::wstring difference;
    if (there->ahead) {
        const int size = std::abs(there->ahead);
        difference = (there->ahead > 0 ? L" +" : L" -") + std::to_wstring(size / 60) + L"時間";
        if (size % 60) difference += std::to_wstring(size % 60) + L"分";
    }
    for (const auto& rest : {day + difference, day, std::wstring()}) {
        auto line = name + L" " + time + rest;
        if (fits(line)) return line;
    }
    for (size_t units = name.size(); units > 1; --units) {
        auto line = cut(name, units - 1) + L"… " + time;
        if (fits(line)) return line;
    }
    return time;
}

// now and utc are the same moment. longDate is the date as Windows writes it for the user. grid: the host draws
// grids. The default size with no other city is the clock as it has always looked.
inline Face draw(const SYSTEMTIME& now, const SYSTEMTIME& utc, const std::wstring& longDate, const Options& options,
    luardex::Size room, bool grid) {
    std::vector<const City*> cities;
    for (const auto& city : options.cities)
        if (!city.name.empty()) cities.push_back(&city);
    const int count = static_cast<int>(cities.size());
    // The written out date stays where one line takes it, and from the declared width also where it wraps.
    const bool oneLine = !longDate.empty() && dateWidth(longDate) <= room.width;
    const bool wraps = !oneLine && !longDate.empty() && room.width >= fullDateWidth;
    const int dateHeight = (wraps ? 2 : 1) * labelLine;
    const bool large = options.detail && grid && room.width >= 7 * weekColumn &&
        room.height >= titleLine + (options.date ? gap + dateHeight : 0) + count * (gap + labelLine) + gap + weekRows;

    // The largest form of the time that fits. Seconds that were asked for come before the size of the figures.
    const bool wanted = options.seconds; // A larger widget alone never makes the clock wake every second.
    const int half = options.hour24 ? 0 : gap + textWidth(L"午後", 12);
    const auto fits = [&](bool seconds, int size) {
        return textWidth(seconds ? L"00:00:00" : L"00:00", size) + half <= room.width;
    };
    bool seconds = false, title = false, chosen = false;
    for (const bool with : {true, false}) {
        if (chosen || (with && !wanted)) continue;
        if (room.height >= titleLine && fits(with, 20)) title = chosen = true;
        else if (fits(with, 14)) chosen = true;
        if (chosen) seconds = with;
    }

    // The date for beside the time, where no line is left for it. It goes there only if it fits beside the widest
    // form of the time that may be drawn, so that a larger widget does not lose it to larger figures.
    std::wstring shortDate;
    if (options.date) {
        const auto days = dayNumber(now.wYear, now.wMonth, now.wDay);
        shortDate = std::to_wstring(now.wMonth) + L"月" + std::to_wstring(now.wDay) + L"日(" +
            dayName(weekday(days)) + L")";
    }
    const bool beside = options.date &&
        textWidth(wanted ? L"00:00:00" : L"00:00", 20) + half + gap + textWidth(shortDate, 12) <= room.width;

    // What is shown under a time line of this height: how many cities, and the date under it, if it is there.
    const auto under = [&](int head) {
        int used = head;
        const int cityRows = std::min(count, std::max(0, (room.height - used) / (gap + labelLine)));
        used += cityRows * (gap + labelLine);
        std::wstring date;
        // Without cities the date may reach into the padding, as it did before the clock knew its size.
        const int limit = room.height + (count ? 0 : below);
        if (options.date) {
            if ((oneLine || wraps) && used + gap + dateHeight <= limit) date = longDate;
            else if (used + gap + labelLine <= limit && textWidth(shortDate, 12) <= room.width) date = shortDate;
        }
        return std::pair{cityRows, date};
    };
    auto [cityRows, date] = under(textLine);
    // Large figures only where they take nothing away: a larger widget must not show less than a smaller one.
    if (title) {
        const auto [grown, grownDate] = under(titleLine);
        if (grown >= cityRows && (date.empty() || !grownDate.empty() || beside)) cityRows = grown, date = grownDate;
        else title = false;
    }

    Face face;
    face.seconds = seconds;
    auto line = face.view.row();
    line.text(timeText(now, options.hour24, seconds), title ? L"title" : L"strong");
    if (!options.hour24) line.label(halfDay(now));
    if (date.empty() && beside) line.label(shortDate);
    if (!date.empty()) face.view.label(date);
    for (int index = 0; index < cityRows; ++index) {
        const City& city = *cities[static_cast<size_t>(index)];
        std::optional<CityClock> there;
        if (city.zone) there = cityClock(utc, now, *city.zone);
        face.view.label(cityLine(city, there, options.hour24, room.width));
    }
    if (large) {
        const auto today = dayNumber(now.wYear, now.wMonth, now.wDay);
        const auto first = today - weekday(today);
        std::vector<luardex::Cell> cells;
        const auto tone = [](int column) { return column == 0 ? L"danger" : column == 6 ? L"warning" : L""; };
        for (int column = 0; column < 7; ++column) cells.push_back({dayName(column), tone(column)});
        for (int column = 0; column < 7; ++column) {
            const bool is = first + column == today;
            cells.push_back({std::to_wstring(dayOfMonth(first + column)), is ? L"accent" : tone(column), is});
        }
        face.view.grid(7, cells);
    }
    return face;
}
}
