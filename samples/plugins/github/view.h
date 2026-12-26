#pragma once
// What the panel and the widget draw of the repository. A pure function of the room and of what is known: in a
// small widget the lines that matter least are left out. Nothing here communicates.
#include "luardex_plugin.h"
#include "monitor.h"
#include <cstdio>
#include <vector>

namespace gh {
// The width of a text with letters of the Latin alphabet at 8 and every other one at 13.
inline int widthOf(std::wstring_view text) {
    int width = 0;
    for (const wchar_t c : text) width += c < 0x2E80 ? 8 : 13;
    return width;
}
// One line of this width.
inline std::wstring oneLine(std::wstring_view text, int width) {
    if (widthOf(text) <= width) return std::wstring(text);
    std::wstring result;
    for (const wchar_t c : text) {
        if (widthOf(result) + widthOf(std::wstring_view(&c, 1)) + 13 > width) break;
        result += c;
    }
    if (!result.empty() && result.back() >= 0xD800 && result.back() <= 0xDBFF) result.pop_back();
    return result + L"\u2026";
}

inline std::wstring clockText(long long seconds) {
    ULARGE_INTEGER ticks{};
    ticks.QuadPart = (static_cast<unsigned long long>(seconds) + 11644473600ull) * 10000000ull;
    const FILETIME file{ticks.LowPart, ticks.HighPart};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&file, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return L"--:--";
    wchar_t text[16]{};
    swprintf_s(text, L"%02u:%02u", local.wHour, local.wMinute);
    return text;
}

inline bool hasFigures(const Shown& shown) {
    return shown.stars || shown.pulls || shown.release || shown.ci != Ci::unknown;
}
// The one sentence about the state, the same in a few letters for a widget too low for it, and whether it says
// why there is nothing newer.
struct Status {
    std::wstring text, brief;
    bool matters = true;
};
inline Status statusOf(const Shown& shown) {
    if (shown.invalid) return {L"リポジトリ名は owner/name の形で入れてください", L"名前の誤り"};
    if (!shown.configured) return {L"設定でリポジトリ（owner/name）を入れると確認します", L"未設定"};
    if (shown.busy) return {L"確認中", L"確認中", !hasFigures(shown)};
    const std::wstring again = shown.next ? clockText(shown.next) + L" 以降に確認します" : std::wstring{};
    if (shown.limitedNow) return {L"回数の上限です。" + again, L"回数の上限"};
    switch (shown.problem) {
    case Problem::offline: return {L"GitHub に接続できません", L"接続なし"};
    case Problem::notFound: return {L"見つかりません（公開リポジトリだけです）", L"未発見"};
    case Problem::moved: return {L"移動しました。新しい名前を設定してください", L"移動済み"};
    case Problem::unreadable: return {L"応答の一部を読めませんでした", L"読取失敗"};
    case Problem::refused: {
        const auto number = std::to_wstring(shown.status);
        return {L"GitHub がエラーを返しました（" + number + L"）", L"エラー " + number};
    }
    case Problem::none:
    case Problem::limited: break;
    }
    const bool matters = !hasFigures(shown);
    if (shown.fetched) return {clockText(shown.fetched) + L" に確認", L"確認済み", matters};
    return {again.empty() ? L"まだ確認していません" : again, L"未確認", matters};
}

struct Line {
    std::wstring text, tone; // With a tone it is a badge.
    bool strong = false, label = false;
    int priority = 0, height = 0;
};

// The lines in the order they are shown, with the order in which they are given room.
inline std::vector<Line> linesOf(const Shown& shown, luardex::Size room) {
    constexpr int line = 20, badge = 24;
    const int width = room.width;
    std::vector<Line> lines;
    const auto add = [&](std::wstring text, int priority, bool label = false, bool strong = false) {
        lines.push_back({oneLine(text, width), {}, strong, label, priority, line});
    };
    if (shown.configured) {
        add(shown.repo, 3, false, true);
        if (shown.ci != Ci::unknown) {
            const bool good = shown.ci == Ci::success, bad = shown.ci == Ci::failure, busy = shown.ci == Ci::running;
            const wchar_t* words = good ? L"CI 成功" : bad ? L"CI 失敗" : busy ? L"CI 実行中" :
                shown.ci == Ci::none ? L"CI なし" : shown.ci == Ci::noBranch ? L"main なし" : L"CI 未判定";
            lines.push_back({words, good ? L"accent" : bad ? L"danger" : busy ? L"warning" : L"neutral", false, false, 1,
                badge});
        }
        if (shown.stars) add(L"スター " + std::to_wstring(*shown.stars), 2);
        if (shown.issues && shown.pulls)
            add(L"Issue " + std::to_wstring(*shown.issues) + L"・PR " + std::to_wstring(*shown.pulls), 4);
        if (shown.release) {
            add(shown.release->tag.empty() ? std::wstring(L"リリースなし")
                : (shown.release->early ? L"先行版 " : L"版 ") + shown.release->tag, 5);
            if (!shown.release->date.empty()) add(L"公開 " + shown.release->date, 7, true);
        }
    }
    // A sentence that says why is wrapped and not cut, and is given in a few letters where it cannot fit: old
    // figures must not stand there without it. The time of the last round takes one line.
    const Status status = statusOf(shown);
    const int across = std::max(1, width);
    const int wrapped = 18 * std::max(1, (widthOf(status.text) + across - 1) / across);
    if (!status.matters) lines.push_back({oneLine(status.text, width), {}, false, true, 6, line});
    else if (wrapped <= room.height) lines.push_back({status.text, {}, false, true, 0, wrapped});
    else lines.push_back({oneLine(status.brief, width), {}, false, true, 0, line});
    return lines;
}

inline luardex::View draw(const Shown& shown, luardex::Size room) {
    constexpr int gap = 8;
    auto lines = linesOf(shown, room);
    std::vector<bool> taken(lines.size());
    int used = -gap;
    for (int priority = 0; priority <= 7; ++priority)
        for (size_t at = 0; at < lines.size(); ++at) {
            if (lines[at].priority != priority || used + gap + lines[at].height > room.height) continue;
            taken[at] = true;
            used += gap + lines[at].height;
        }
    luardex::View view;
    for (size_t at = 0; at < lines.size(); ++at) {
        const Line& one = lines[at];
        if (!taken[at]) continue;
        if (!one.tone.empty()) view.badge(one.text, one.tone);
        else if (one.label) view.label(one.text);
        else view.text(one.text, one.strong ? L"strong" : L"");
    }
    return view;
}
}
