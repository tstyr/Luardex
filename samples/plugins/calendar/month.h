#pragma once
// The month of the calendar widget: its days, what it shows of them in the room it has, and when the next day
// begins. No clock is read here: the date of today and the moment are handed in, so that CTest can set them.
#include "luardex_plugin.h"
#include <windows.h>
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace monthview {
// The heights of the host's parts in DIP, taken generously: what does not fit in a widget is cut off.
inline constexpr int labelLine = 18, textLine = 21, titleLine = 29, gap = 8, button = 34, cell = 26;
inline constexpr int column = 24, monthRows = 7 * cell, weekRows = 2 * cell; // Six weeks under the names.

// The width of one line in a font of this size, as generous as the widest face the settings offer. A Japanese
// character counts a little more than the size, for the fonts that round up at 125 and 175%.
inline int textWidth(std::wstring_view text, int size) {
    int hundredths = 0;
    for (const wchar_t c : text)
        hundredths += c >= 0x2000 ? 106 : c == L' ' || c == L':' || c == L'.' ? 40 :
            c == L'M' || c == L'W' || c == L'm' || c == L'%' ? 115 : 68;
    return (hundredths * size + 99) / 100;
}

struct Date {
    int year = 2000, month = 1, day = 1;
};
struct YearMonth {
    int year = 2000, month = 1;
    bool operator==(const YearMonth&) const = default;
};

inline bool leapYear(int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }
inline int daysIn(YearMonth of) {
    constexpr std::array days{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return of.month == 2 && leapYear(of.year) ? 29 : days[static_cast<size_t>(of.month - 1)];
}
inline YearMonth addMonths(YearMonth from, int months) {
    const int all = from.year * 12 + from.month - 1 + months;
    return {all / 12, all % 12 + 1};
}
// Days since 1970-01-01.
inline long long dayNumber(Date date) {
    const int year = date.year - (date.month <= 2);
    const int era = (year >= 0 ? year : year - 399) / 400;
    const int ofEra = year - era * 400;
    const int ofYear = (153 * (date.month > 2 ? date.month - 3 : date.month + 9) + 2) / 5 + date.day - 1;
    return static_cast<long long>(era) * 146097 + ofEra * 365 + ofEra / 4 - ofEra / 100 + ofYear - 719468;
}
inline Date dateOf(long long days) {
    days += 719468;
    const long long era = (days >= 0 ? days : days - 146096) / 146097;
    const int ofEra = static_cast<int>(days - era * 146097);
    const int ofEraYear = (ofEra - ofEra / 1460 + ofEra / 36524 - ofEra / 146096) / 365;
    const int ofYear = ofEra - (365 * ofEraYear + ofEraYear / 4 - ofEraYear / 100);
    const int month = (5 * ofYear + 2) / 153;
    const int number = month < 10 ? month + 3 : month - 9;
    return {static_cast<int>(ofEraYear + era * 400) + (number <= 2), number, ofYear - (153 * month + 2) / 5 + 1};
}
// 0 is Sunday.
inline int weekday(long long days) { return static_cast<int>(((days + 4) % 7 + 7) % 7); }

// The days of a month under the names of the week: 0 for the empty places before the first.
inline std::vector<int> monthCells(YearMonth of, bool mondayFirst) {
    const int first = weekday(dayNumber({of.year, of.month, 1}));
    std::vector<int> cells(static_cast<size_t>((first - (mondayFirst ? 1 : 0) + 7) % 7), 0);
    for (int day = 1; day <= daysIn(of); ++day) cells.push_back(day);
    return cells;
}

inline const wchar_t* dayName(int weekday) {
    constexpr std::array names{L"日", L"月", L"火", L"水", L"木", L"金", L"土"};
    return names[static_cast<size_t>(weekday)];
}
// The weekend in other colours. A grid has no blue for Saturday: it takes the other tone there is.
inline const wchar_t* tone(int weekday) { return weekday == 0 ? L"danger" : weekday == 6 ? L"warning" : L""; }
inline std::wstring monthTitle(YearMonth of) {
    return std::to_wstring(of.year) + L"年" + std::to_wstring(of.month) + L"月";
}

inline void addNames(std::vector<luardex::Cell>& cells, bool mondayFirst) {
    for (int index = 0; index < 7; ++index) {
        const int day = (index + (mondayFirst ? 1 : 0)) % 7;
        cells.push_back({dayName(day), tone(day)});
    }
}

// viewed: a month that was turned to; empty: the one of today. Only a widget large enough to turn the pages
// shows another month. grid: the host draws grids.
inline luardex::View draw(Date today, std::optional<YearMonth>& viewed, bool mondayFirst, luardex::Size room,
    bool grid, bool tallRows = false) {
    luardex::View view;
    const YearMonth current{today.year, today.month};
    // The days have reached the month that was turned to: from here it follows today again.
    if (viewed == current) viewed.reset();
    const long long day = dayNumber(today);
    const bool wide = grid && room.width >= 7 * column;
    const auto buttonWide = [](std::wstring_view label) { return textWidth(label, 14) + 28; };

    // The header of the large form: the month, and the buttons with the longest words that leave it its room.
    const YearMonth shown = viewed.value_or(current);
    const bool away = shown != current;
    struct Words {
        const wchar_t *previous, *now, *next;
    };
    std::optional<Words> words;
    for (const Words& form : {Words{L"前月", L"今月", L"翌月"}, Words{L"前", L"今月", L"次"}, Words{L"前", nullptr, L"次"}}) {
        const int buttons = buttonWide(form.previous) + gap + buttonWide(form.next) + gap +
            (form.now ? buttonWide(form.now) + gap : 0);
        // With two to spare: the parts of this row are rounded one by one at other scales.
        if (textWidth(monthTitle(shown), 14) + buttons + 2 <= room.width) {
            words = form;
            break;
        }
    }
    const bool large = wide && words && room.height >= button + gap + monthRows;
    const YearMonth month = large ? shown : current;
    const auto addMonth = [&](int tall = cell) {
        std::vector<luardex::Cell> cells;
        addNames(cells, mondayFirst);
        const auto days = monthCells(month, mondayFirst);
        for (size_t index = 0; index < days.size(); ++index) {
            const int number = days[index];
            const int of = (static_cast<int>(index % 7) + (mondayFirst ? 1 : 0)) % 7;
            const bool is = number == today.day && month == current;
            if (!number) cells.push_back({L""});
            else cells.push_back({std::to_wstring(number), is ? L"accent" : tone(of), is});
        }
        view.grid(7, cells, tall > cell ? tall : 0);
    };

    if (large) {
        auto head = view.row();
        head.text(monthTitle(month), L"strong");
        head.button(L"prev", words->previous);
        if (away && words->now) head.button(L"today", words->now);
        head.button(L"next", words->next);
        // Taller rows where the widget has room to spare. Six weeks under the names always fit, so the rows stay as
        // they are while the pages are turned, and a little is left for the rounding at other scales.
        const int most = std::min(luardex::wire::gridRowHigh, std::max(cell, room.width / 7));
        addMonth(tallRows ? std::clamp((room.height - button - gap - 4) / 7, cell, most) : cell);
        return view;
    }
    if (wide && room.height >= monthRows) {
        // The heading takes only the weeks the month has, and is a smaller one where the bold one is too tall by
        // a little. A month of six weeks has no room for either just above the height at which its days fit.
        const int rows = (1 + static_cast<int>(monthCells(month, mondayFirst).size() + 6) / 7) * cell;
        if (room.height >= textLine + gap + rows) view.text(monthTitle(month), L"strong");
        else if (room.height >= labelLine + gap + rows) view.label(monthTitle(month));
        addMonth();
        return view;
    }
    const auto date = std::to_wstring(today.month) + L"月" + std::to_wstring(today.day) + L"日";
    const auto name = std::wstring(dayName(weekday(day)));
    if (wide && room.height >= weekRows) {
        if (room.height >= textLine + gap + weekRows) view.text(date + L"(" + name + L")", L"strong");
        else if (room.height >= labelLine + gap + weekRows) view.label(date + L"(" + name + L")");
        std::vector<luardex::Cell> cells;
        addNames(cells, mondayFirst);
        const long long first = day - (weekday(day) - (mondayFirst ? 1 : 0) + 7) % 7;
        for (int index = 0; index < 7; ++index) {
            const bool is = first + index == day;
            cells.push_back({std::to_wstring(dateOf(first + index).day),
                is ? L"accent" : tone(weekday(first + index)), is});
        }
        view.grid(7, cells);
        return view;
    }
    const auto brief = std::to_wstring(today.month) + L"/" + std::to_wstring(today.day) + L"(" + name + L")";
    const bool two = room.height >= titleLine + gap + labelLine;
    const bool big = room.height >= titleLine;
    const auto full = two ? date : date + L"(" + name + L")";
    if (big && textWidth(full, 20) <= room.width) view.text(full, L"title");
    else view.text(two && textWidth(date, 14) <= room.width ? date : brief, L"strong");
    if (two) view.label(name + L"曜日");
    return view;
}

// A button of the header. True when another month is to be shown.
inline bool turn(std::wstring_view id, std::optional<YearMonth>& viewed, Date today) {
    const YearMonth current{today.year, today.month};
    if (id == L"today") {
        const bool away = viewed.has_value();
        viewed.reset();
        return away;
    }
    const int step = id == L"prev" ? -1 : id == L"next" ? 1 : 0;
    if (!step) return false;
    const YearMonth next = addMonths(viewed.value_or(current), step);
    if (next.year < 1601 || next.year > 9999) return false;
    if (next == current) viewed.reset(); // And so it follows today again.
    else viewed = next;
    return true;
}

// The first moment after now at which the date is another one, in the units of a FILETIME (UTC). zone: that of
// this PC when empty. Days of 23 and 25 hours, and places where summer time begins at midnight, are covered.
// ahead: how far the clock of this PC is ahead of UTC at now. Where the rules of the zone say otherwise, as on
// a PC that does not adjust for summer time, the clock of the PC is followed, which is what today is read from.
inline unsigned long long nextDay(unsigned long long now, const DYNAMIC_TIME_ZONE_INFORMATION* zone = nullptr,
    std::optional<long long> ahead = std::nullopt) {
    constexpr unsigned long long second = 10'000'000ull, quarter = 900 * second, wholeDay = 96 * quarter;
    if (ahead) {
        const FILETIME file{static_cast<DWORD>(now), static_cast<DWORD>(now >> 32)};
        SYSTEMTIME utc{}, local{};
        FILETIME ruled{};
        if (FileTimeToSystemTime(&file, &utc) && SystemTimeToTzSpecificLocalTimeEx(zone, &utc, &local) &&
            SystemTimeToFileTime(&local, &ruled)) {
            const auto there = static_cast<long long>(static_cast<unsigned long long>(ruled.dwHighDateTime) << 32 |
                ruled.dwLowDateTime);
            // A SYSTEMTIME holds milliseconds, so a little less than a minute apart is the same.
            const auto apart = there - static_cast<long long>(now) - *ahead;
            if (apart > static_cast<long long>(60 * second) || apart < -static_cast<long long>(60 * second)) {
                const auto here = now + static_cast<unsigned long long>(*ahead);
                return (here / wholeDay + 1) * wholeDay - static_cast<unsigned long long>(*ahead);
            }
        }
    }
    const auto localDay = [zone](unsigned long long moment) -> std::optional<long long> {
        const FILETIME file{static_cast<DWORD>(moment), static_cast<DWORD>(moment >> 32)};
        SYSTEMTIME utc{}, local{};
        if (!FileTimeToSystemTime(&file, &utc) || !SystemTimeToTzSpecificLocalTimeEx(zone, &utc, &local))
            return std::nullopt;
        return dayNumber({local.wYear, local.wMonth, local.wDay});
    };
    const auto today = localDay(now);
    if (!today) return now + 3600 * second;
    const Date next = dateOf(*today + 1);
    SYSTEMTIME midnight{}, utc{};
    midnight.wYear = static_cast<WORD>(next.year);
    midnight.wMonth = static_cast<WORD>(next.month);
    midnight.wDay = static_cast<WORD>(next.day);
    FILETIME file{};
    if (!TzSpecificLocalTimeToSystemTimeEx(zone, &midnight, &utc) || !SystemTimeToFileTime(&utc, &file))
        return now + 3600 * second;
    auto found = static_cast<unsigned long long>(file.dwHighDateTime) << 32 | file.dwLowDateTime;
    found = std::max(found, now + second);
    // Where there is no 00:00 on that day, the conversion can still be in the day before.
    for (int step = 0; step < 200; ++step, found += quarter)
        if (const auto there = localDay(found); !there || *there > *today) break;
    return found;
}
}
