#pragma once
// What the weather widget shows of the forecast the application holds, in the room it has. Nothing is asked for
// over the network and no clock is read here. The city tells roughly where the user is: it is never logged.
#include "luardex_data.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace weatherview {
// The heights of the host's parts in DIP, taken generously: what does not fit in a widget is cut off.
inline constexpr int labelLine = 18, textLine = 21, titleLine = 29, gap = 8, cell = 26;
inline constexpr int hourColumn = 36, dayColumn = 66;
// The application asks again every 20 minutes while it shows the weather. A forecast older than this has missed
// its turns, and the hours it names may be past a few hours later.
inline constexpr long long oldAfter = 3600, hoursPast = 3 * 3600;

// The width of one line in a font of this size, as generous as the widest face the settings offer. A Japanese
// character is as wide as the font is high, and the font of 14 is 18 pixels rather than 17.5 at 125%: the
// little more keeps a line that just fits from wrapping at such a scale.
inline int textWidth(std::wstring_view text, int size) {
    int hundredths = 0;
    for (const wchar_t c : text)
        hundredths += c >= 0x2000 ? 106 : c == L' ' || c == L':' || c == L'.' ? 40 :
            c == L'M' || c == L'W' || c == L'm' || c == L'%' ? 115 : 68;
    return (hundredths * size + 99) / 100;
}

// Cut to what fits in one line, not between the two halves of one character. Control characters become spaces.
inline std::wstring fitted(std::wstring_view text, int size, int width, size_t most = 128) {
    std::wstring clean(text);
    for (auto& c : clean)
        if (c < 0x20 || c == 0x7F) c = L' ';
    if (clean.size() <= most && textWidth(clean, size) <= width) return clean;
    for (size_t units = std::min(clean.size(), most); units > 0; --units) {
        size_t end = units - 1;
        if (end && clean[end - 1] >= 0xD800 && clean[end - 1] <= 0xDBFF) --end;
        const auto shorter = clean.substr(0, end) + L"…";
        if (textWidth(shorter, size) <= width) return shorter;
    }
    return L"…";
}
// The lines a text that wraps takes, with room to spare for where Japanese may not be broken.
inline int wrappedLines(std::wstring_view text, int size, int width) {
    const int across = std::max(1, width - size);
    return std::max(1, (textWidth(text, size) + across - 1) / across);
}

// The names the application gives the WMO codes, in one character for a cell of a grid and in full.
inline std::wstring shortName(const std::optional<int>& code) {
    if (!code) return L"−";
    if (*code <= 2) return L"晴";
    if (*code == 3) return L"曇";
    if (*code <= 48) return L"霧";
    if (*code <= 67) return L"雨";
    if (*code <= 77) return L"雪";
    if (*code <= 82) return L"雨";
    if (*code <= 86) return L"雪";
    return L"雷";
}
inline std::wstring longName(int code) {
    if (code == 0) return L"快晴";
    if (code == 1) return L"晴れ";
    if (code == 2) return L"晴れ時々くもり";
    if (code == 3) return L"くもり";
    if (code <= 48) return L"霧";
    if (code <= 57) return L"霧雨";
    if (code <= 67) return L"雨";
    if (code <= 77) return L"雪";
    if (code <= 82) return L"にわか雨";
    if (code <= 86) return L"にわか雪";
    return L"雷雨";
}
inline std::wstring degrees(const std::optional<int>& value) {
    return (value ? std::to_wstring(std::clamp(*value, -999, 999)) : std::wstring(L"−")) + L"°";
}

// The day of the month and the weekday of "YYYY-MM-DD", such as "26(土)". Empty for what is not a date.
inline std::wstring dayLabel(std::wstring_view date) {
    int year = 0, month = 0, day = 0;
    if (date.size() != 10 || swscanf_s(std::wstring(date).c_str(), L"%4d-%2d-%2d", &year, &month, &day) != 3 ||
        month < 1 || month > 12 || day < 1 || day > 31 || year < 1601) return {};
    constexpr int offsets[]{0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    constexpr const wchar_t* names[]{L"日", L"月", L"火", L"水", L"木", L"金", L"土"};
    const int before = month < 3 ? year - 1 : year;
    const int weekday = (before + before / 4 - before / 100 + before / 400 + offsets[month - 1] + day) % 7;
    return std::to_wstring(day) + L"(" + names[weekday] + L")";
}

// The clock of this PC at a moment given in seconds since 1970. zone: another one in its place, for the tests.
inline bool localTime(long long seconds, SYSTEMTIME& out, const DYNAMIC_TIME_ZONE_INFORMATION* zone = nullptr) {
    if (seconds <= 0 || seconds > 99999999999LL) return false;
    const unsigned long long ticks = static_cast<unsigned long long>(seconds + 11644473600LL) * 10000000ull;
    const FILETIME file{static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
    SYSTEMTIME utc{};
    if (!FileTimeToSystemTime(&file, &utc)) return false;
    return zone ? SystemTimeToTzSpecificLocalTimeEx(zone, &utc, &out) != FALSE :
        SystemTimeToTzSpecificLocalTime(nullptr, &utc, &out) != FALSE;
}

// How far the clock at the city is ahead of UTC, in seconds: the time the reading was taken on that clock, against
// the moment it was received. A reading is up to a quarter of an hour old and zones are whole quarters of an hour,
// so the difference is rounded up to one. Empty where the application did not tell both.
inline std::optional<long long> cityAhead(const luardex::Weather& weather) {
    const auto& text = weather.updated; // YYYY-MM-DD HH:MM
    if (text.size() != 16 || text[4] != L'-' || text[7] != L'-' || text[10] != L' ' || text[13] != L':' ||
        weather.fetched <= 0 || weather.fetched > 99999999999LL) return std::nullopt;
    const auto part = [&](size_t at, size_t length) {
        int value = 0;
        for (size_t index = at; index < at + length; ++index) {
            if (text[index] < L'0' || text[index] > L'9') return -1;
            value = value * 10 + (text[index] - L'0');
        }
        return value;
    };
    const int year = part(0, 4), month = part(5, 2), day = part(8, 2), hour = part(11, 2), minute = part(14, 2);
    if (year < 1970 || month < 1 || day < 1 || hour < 0 || minute < 0) return std::nullopt;
    const SYSTEMTIME taken{static_cast<WORD>(year), static_cast<WORD>(month), 0, static_cast<WORD>(day),
        static_cast<WORD>(hour), static_cast<WORD>(minute), 0, 0};
    FILETIME file{};
    if (!SystemTimeToFileTime(&taken, &file)) return std::nullopt;
    const auto ticks = static_cast<unsigned long long>(file.dwHighDateTime) << 32 | file.dwLowDateTime;
    // Half a minute to spare for a clock of this PC that is a little behind.
    const long long apart = static_cast<long long>(ticks / 10000000ull) - 11644473600LL - weather.fetched + 870;
    const long long ahead = (apart >= 0 ? apart : apart - 899) / 900 * 900;
    if (ahead < -12 * 3600 || ahead > 14 * 3600) return std::nullopt;
    return ahead;
}

// The date at the city, as the days of a forecast are written; empty where it is not told.
inline std::wstring cityDate(const luardex::Weather& weather, long long now) {
    const auto ahead = cityAhead(weather);
    if (!ahead || now <= 0 || now > 99999999999LL) return {};
    const unsigned long long ticks = static_cast<unsigned long long>(now + *ahead + 11644473600LL) * 10000000ull;
    const FILETIME file{static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
    SYSTEMTIME time{};
    if (!FileTimeToSystemTime(&file, &time)) return {};
    wchar_t text[16]{};
    swprintf_s(text, L"%04u-%02u-%02u", time.wYear, time.wMonth, time.wDay);
    return text;
}

// The first moment after now at which the date on the clock of this PC is another one; 0 where it cannot be told.
inline long long nextPcDay(long long now, const DYNAMIC_TIME_ZONE_INFORMATION* zone = nullptr) {
    SYSTEMTIME time{};
    if (!localTime(now, time, zone)) return 0;
    long long midnight = now + 86400 - (time.wHour * 3600 + time.wMinute * 60 + time.wSecond);
    const auto another = [&](long long at) {
        SYSTEMTIME there{};
        return localTime(at, there, zone) && there.wDay != time.wDay;
    };
    // A day on which summer time begins or ends has 23 or 25 hours.
    if (another(midnight - 3600)) midnight -= 3600;
    else if (!another(midnight)) midnight += 3600;
    return midnight;
}
// When a forecast was received, on the clock of this PC; with the date when that was not today.
inline std::wstring receivedText(long long fetched, long long now,
    const DYNAMIC_TIME_ZONE_INFORMATION* zone = nullptr) {
    SYSTEMTIME then{}, today{};
    if (!localTime(fetched, then, zone) || !localTime(now, today, zone)) return {};
    wchar_t text[32]{};
    if (then.wYear == today.wYear && then.wMonth == today.wMonth && then.wDay == today.wDay)
        swprintf_s(text, L"%02u:%02u", then.wHour, then.wMinute);
    else swprintf_s(text, L"%u/%u %02u:%02u", then.wMonth, then.wDay, then.wHour, then.wMinute);
    return text;
}

// The forecast is no longer the current one: the application says so, or it is old by now. now is in seconds
// since 1970, as fetched is.
inline bool isOld(const luardex::Weather& weather, long long now) {
    return weather.stale || (weather.fetched > 0 && now - weather.fetched >= oldAfter);
}

// The next moment after now at which what is shown changes although nothing is sent: the forecast turns old,
// the hours it names may be past, or a day begins, at the city for the days and on this PC for the time the
// forecast was received. In seconds since 1970; 0: nothing will change.
inline long long nextWake(const luardex::Weather& weather, long long now,
    const DYNAMIC_TIME_ZONE_INFORMATION* zone = nullptr) {
    if (!weather.available || weather.fetched <= 0) return 0;
    long long next = 0;
    const auto consider = [&](long long at) {
        if (at > now && (!next || at < next)) next = at;
    };
    if (!weather.stale) consider(weather.fetched + oldAfter);
    consider(weather.fetched + hoursPast);
    if (const auto ahead = cityAhead(weather)) consider(((now + *ahead) / 86400 + 1) * 86400 - *ahead);
    consider(nextPcDay(now, zone));
    return next;
}
// The longest of these that fits in the height, as wrapping text under what already takes up `used`.
inline void addReason(luardex::View& view, const std::vector<std::wstring>& forms, int& used, luardex::Size room) {
    for (const auto& form : forms) {
        const int height = gap + labelLine * wrappedLines(form, 12, room.width);
        if (form.size() <= 128 && used + height <= room.height) {
            view.label(form);
            used += height;
            return;
        }
    }
}

// received: nothing has come from the host yet when empty. grid: the host draws grids.
inline luardex::View draw(const std::optional<luardex::Weather>& received, long long now, luardex::Size room,
    bool grid, const DYNAMIC_TIME_ZONE_INFORMATION* zone = nullptr, bool tallRows = false) {
    luardex::View view;
    const int width = room.width;
    if (!received || !received->available) {
        const bool unknown = received && received->notFound;
        const std::wstring head = unknown ? L"都市が見つかりません" :
            !received ? L"天気を待っています" : L"天気がまだありません";
        const bool wide = textWidth(head, 14) <= width;
        view.text(wide ? head : unknown ? L"都市なし" : L"天気なし", L"strong");
        int used = textLine;
        if (unknown)
            addReason(view, {L"設定の「天気」で都市名と都道府県を確認してください", L"設定の「天気」で都市を変更"}, used, room);
        else if (!received)
            addReason(view, {L"本体から天気の情報が届くと表示します", L"本体の情報を待っています"}, used, room);
        else addReason(view, {L"都市が未設定か、まだ取得できていません。設定の「天気」で都市を保存し、"
                L"「トップバーに表示」か「ウィジェットに表示」をオンにしてください",
            L"設定の「天気」で都市を保存し、表示をオンにしてください", L"設定の「天気」を確認"}, used, room);
        return view;
    }

    const luardex::Weather& weather = *received;
    const bool old = isOld(weather, now);
    const std::wstring condition = weather.code ? longName(*weather.code) : std::wstring();
    const std::wstring temperature = degrees(weather.temperature);
    if (room.height < titleLine) {
        view.text(fitted((old ? L"古 " : L"") + temperature + L" " + (weather.code ? shortName(weather.code) : L""), 14,
            width), L"strong");
        return view;
    }
    int used = titleLine;
    auto head = view.row();
    head.text(temperature, L"title");
    const int beside = width - gap - std::max(34, textWidth(temperature, 20));
    const bool context = used + gap + labelLine <= room.height;
    // Values of an earlier day are named by that day: the day at the city, or on this PC where that is not told.
    const auto at = old ? receivedText(weather.fetched, now, zone) : std::wstring();
    const auto cityToday = cityDate(weather, now);
    std::wstring earlier;
    if (old && !cityToday.empty()) {
        const auto taken = weather.updated.substr(0, 10);
        if (taken < cityToday)
            earlier = std::to_wstring(std::stoi(taken.substr(5, 2))) + L"/" +
                std::to_wstring(std::stoi(taken.substr(8, 2))) + L" の値";
    } else if (const auto space = at.find(L' '); space != std::wstring::npos) earlier = at.substr(0, space) + L" の値";
    std::vector<std::wstring> words;
    if (old && !context) words = {earlier, L"古い値"}; // No line below to say so.
    if (!condition.empty()) words.insert(words.end(), {condition, shortName(weather.code)});
    for (const auto& form : words)
        if (!form.empty() && textWidth(form, 12) <= beside) {
            head.label(form);
            break;
        }

    // One line of context: that the values are old comes before the name of the place.
    if (context) {
        std::wstring line;
        if (old) {
            for (const auto& form : {at.empty() ? std::wstring(L"古い値です") : L"古い値（" + at + L" 取得）",
                    earlier, std::wstring(L"古い値")})
                if (!form.empty() && textWidth(form, 12) <= width) {
                    line = form;
                    break;
                }
        } else if (!weather.city.empty()) line = fitted(weather.city, 12, width);
        if (!line.empty()) {
            view.label(line);
            used += gap + labelLine;
        }
    }
    if (old)
        addReason(view, {L"天気を更新できていません。ネットワークを確認するか、設定の「天気」で「保存して更新」を押してください",
            L"ネットワークと設定の「天気」を確認してください", L"更新できていません"}, used, room);

    // The hours and the days, in a grid each. A cell cuts what does not fit its column, so there are only as
    // many columns as the widest cell allows, with a pixel to spare for the rounding at other scales.
    const bool hoursStillAhead = !(weather.fetched > 0 && now - weather.fetched >= hoursPast);
    int hourWide = hourColumn;
    for (const auto& hour : weather.hours) hourWide = std::max(hourWide, textWidth(degrees(hour.temperature), 14) + 1);
    const int across = static_cast<int>(std::min<size_t>({weather.hours.size(), static_cast<size_t>(width / hourWide), 8}));
    const bool hours = grid && hoursStillAhead && across >= 3 && used + gap + 3 * cell <= room.height;
    const int below = hours ? gap + 3 * cell : 0;

    std::vector<const luardex::Weather::Day*> days;
    for (const auto& day : weather.days) // Those that are over at the city are left out.
        if (days.size() < 7 && day.date >= cityToday && !dayLabel(day.date).empty()) days.push_back(&day);
    const auto range = [](const luardex::Weather::Day& day) { return degrees(day.high) + L"/" + degrees(day.low); };
    int dayWide = dayColumn;
    for (const auto* day : days) dayWide = std::max(dayWide, textWidth(range(*day), 14) + 1);
    const int columns = width >= 3 * dayWide ? 3 : 2;
    const int rows = grid && width >= 2 * dayWide ?
        std::min(static_cast<int>(days.size()), std::max(0, (room.height - used - below - gap) / cell)) : 0;
    const bool week = rows >= 2;

    // Today's highest and lowest, unless the list of days below shows them.
    if (!week && !days.empty() && (days.front()->high || days.front()->low) &&
        used + gap + labelLine <= room.height - below) {
        const auto& today = *days.front();
        for (const auto& form : {L"最高 " + degrees(today.high) + L" / 最低 " + degrees(today.low),
                degrees(today.high) + L" / " + degrees(today.low)})
            if (textWidth(form, 12) <= width) {
                view.label(form);
                used += gap + labelLine;
                break;
            }
    }
    if (hours) {
        std::vector<luardex::Cell> cells;
        const auto first = weather.hours.begin();
        for (int index = 0; index < across; ++index) {
            const auto& time = first[index].time; // HH:MM at the city.
            cells.push_back({time.size() == 5 ? time.substr(0, 2) + L"時" : L""});
        }
        for (int index = 0; index < across; ++index) cells.push_back({shortName(first[index].code)});
        for (int index = 0; index < across; ++index) cells.push_back({degrees(first[index].temperature), {}, true});
        view.grid(across, cells);
    }
    if (week) {
        std::vector<luardex::Cell> cells;
        for (int row = 0; row < rows; ++row) {
            const auto& day = *days[static_cast<size_t>(row)];
            cells.push_back({dayLabel(day.date)});
            if (columns == 3) cells.push_back({shortName(day.code)});
            cells.push_back({range(day), {}, true});
        }
        // The large form, the hours and every day: where room is still left, the days get taller rows. What is shown
        // stays the same.
        const int spare = std::max(0, room.height - used - below - gap - rows * cell - 4); // 4: for rounding.
        const bool whole = hours && static_cast<size_t>(rows) == days.size();
        const int tall = tallRows && whole ? std::min(cell + spare / rows, luardex::wire::gridRowHigh) : cell;
        view.grid(columns, cells, tall > cell ? tall : 0);
    }
    return view;
}
}
