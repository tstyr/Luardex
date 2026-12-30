#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

// Pure, read-only diagnostic snapshot and Markdown report formatter.
// Contains no Windows API dependencies and intentionally excludes notification
// bodies, search queries, secrets, personal local paths, usernames, and
// plugin executable paths/arguments.
namespace dx {

inline constexpr std::size_t diagnosticMaxTextLength = 128;
inline constexpr std::size_t diagnosticMaxIdLength = 64;
inline constexpr std::size_t diagnosticMaxCodeLength = 96;
inline constexpr std::wstring_view diagnosticUnmeasured = L"未計測";
inline constexpr std::wstring_view diagnosticUserPathMask = L"<user-path>";
inline constexpr std::wstring_view diagnosticUncPathMask = L"<unc-path>";
inline constexpr std::wstring_view diagnosticDefaultCpuDenominator = L"全論理コア比";

struct DiagnosticResolution {
    std::uint32_t width{};
    std::uint32_t height{};
};

// Display topology only: no device paths, EDID strings, or serial numbers.
struct DiagnosticDisplay {
    std::uint32_t monitorCount{};
    std::vector<std::uint32_t> dpiValues;
    std::vector<std::uint32_t> refreshRatesHz;
    std::vector<DiagnosticResolution> resolutions;
};

struct DiagnosticRecovery {
    bool guardConfirmed{};
    bool pendingRestore{};
    bool taskbarHidden{};
    std::uint32_t explorerRestartCount{};
    bool unverifiedJournal{};
    std::wstring lastRestoreResultCode;
};

// Unmeasured values are represented as std::nullopt and formatted as "未計測",
// distinct from an actual measured value of 0.
struct DiagnosticPerformance {
    std::optional<double> processPwsMiB;
    std::optional<double> idleCpuPercent;
    std::optional<double> idleSampleSeconds;
    std::wstring cpuDenominator;
    std::optional<double> launchToInputMs;
    std::optional<double> capsuleMaxFrameGapMs;
    std::optional<double> launcherFirstOpenMs;
};

// Per-plugin counters aligned with PluginUsage (CPU: % of 1 core, memory: Private Bytes).
// Intentionally omits executable paths and command-line arguments.
struct DiagnosticPlugin {
    std::wstring id;
    std::wstring stateCode;
    std::wstring waitReason;
    bool running{};
    double cpuPercent{};
    std::uint64_t memoryBytes{};
    std::uint32_t processes{};
    std::uint32_t avgUs{};
    std::uint32_t p95Us{};
    std::uint64_t messages{};
    std::uint32_t timeouts{};
    std::uint32_t errors{};
    std::uint32_t starts{};
    std::uint64_t uptimeMs{};
    bool busy{};
    std::wstring lastFailureCode;
};

struct DiagnosticSnapshot {
    std::wstring appVersion;
    std::wstring buildCommit;
    std::wstring osBuild;
    bool safeMode{};
    bool devProfile{};
    DiagnosticDisplay display;
    DiagnosticRecovery recovery;
    DiagnosticPerformance performance;
    std::vector<DiagnosticPlugin> plugins;
};

namespace diagnostic_detail {

inline bool isAsciiAlpha(wchar_t c) {
    return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z');
}

inline bool isAsciiDigit(wchar_t c) {
    return c >= L'0' && c <= L'9';
}

inline bool isAsciiAlphaNum(wchar_t c) {
    return isAsciiAlpha(c) || isAsciiDigit(c);
}

inline wchar_t toAsciiLower(wchar_t c) {
    return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c - L'A' + L'a') : c;
}

inline bool isSlash(wchar_t c) {
    return c == L'\\' || c == L'/';
}

inline bool isControlOrFormat(wchar_t c) {
    const auto code = static_cast<std::uint32_t>(c);
    return code < 0x20u || (code >= 0x7Fu && code <= 0x9Fu) ||
        code == 0x2028u || code == 0x2029u ||
        (code >= 0x202Au && code <= 0x202Eu) ||
        (code >= 0x2066u && code <= 0x2069u) ||
        code == 0xFEFFu;
}

inline bool isPathStop(wchar_t c) {
    return c == L' ' || isControlOrFormat(c) ||
        c == L'"' || c == L'\'' || c == L'`' ||
        c == L'<' || c == L'>' || c == L'|' ||
        c == L',' || c == L';' || c == L':' ||
        c == L')' || c == L']' || c == L'}';
}

inline bool isBoundaryBefore(std::wstring_view text, std::size_t pos) {
    return pos == 0 || !isAsciiAlphaNum(text[pos - 1]);
}

inline bool startsWithAsciiICase(std::wstring_view text, std::size_t pos, std::wstring_view prefix) {
    if (pos + prefix.size() > text.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (toAsciiLower(text[pos + i]) != toAsciiLower(prefix[i])) return false;
    }
    return true;
}

inline std::size_t consumePathTail(std::wstring_view text, std::size_t pos) {
    const std::size_t start = pos;
    while (pos < text.size() && !isPathStop(text[pos])) {
        ++pos;
    }
    // Avoid swallowing a trailing sentence period right after a path.
    if (pos > start && text[pos - 1] == L'.') {
        if (pos == start + 1 || !isSlash(text[pos - 2])) {
            --pos;
        }
    }
    return pos;
}

inline bool isTokenEnd(std::wstring_view text, std::size_t pos) {
    return pos >= text.size() || isSlash(text[pos]) || isPathStop(text[pos]);
}

inline std::size_t matchDriveUserPath(std::wstring_view text, std::size_t pos) {
    if (pos + 3 > text.size()) return 0;
    if (!isAsciiAlpha(text[pos]) || text[pos + 1] != L':' || !isSlash(text[pos + 2])) return 0;
    const std::size_t afterRoot = pos + 3;
    if (startsWithAsciiICase(text, afterRoot, L"users") && isTokenEnd(text, afterRoot + 5)) {
        return consumePathTail(text, afterRoot + 5);
    }
    if (startsWithAsciiICase(text, afterRoot, L"documents and settings") &&
        isTokenEnd(text, afterRoot + 22)) {
        return consumePathTail(text, afterRoot + 22);
    }
    return 0;
}

// Returns the exclusive end index of a matched sensitive path, or 0 if no match.
inline std::size_t matchSensitivePath(std::wstring_view text, std::size_t pos,
    std::wstring_view& replacement) {
    if (!isBoundaryBefore(text, pos)) return 0;

    // Extended Windows device prefixes: \\?\C:\Users\..., \\?\UNC\server\share\...
    if (pos + 4 <= text.size() && isSlash(text[pos]) && isSlash(text[pos + 1]) &&
        (text[pos + 2] == L'?' || text[pos + 2] == L'.') && isSlash(text[pos + 3])) {
        if (startsWithAsciiICase(text, pos + 4, L"unc") &&
            pos + 8 <= text.size() && isSlash(text[pos + 7])) {
            replacement = diagnosticUncPathMask;
            return consumePathTail(text, pos + 8);
        }
        if (const std::size_t end = matchDriveUserPath(text, pos + 4)) {
            replacement = diagnosticUserPathMask;
            return end;
        }
    }

    // Windows drive user profile paths: C:\Users\<name>\..., C:/Users/<name>/...
    if (const std::size_t end = matchDriveUserPath(text, pos)) {
        replacement = diagnosticUserPathMask;
        return end;
    }

    // Environment-variable or tilde home paths.
    constexpr std::wstring_view envPrefixes[] = {
        L"%userprofile%", L"%localappdata%", L"%appdata%",
        L"%homepath%", L"%temp%", L"%tmp%", L"$home",
    };
    for (const auto prefix : envPrefixes) {
        if (startsWithAsciiICase(text, pos, prefix) && isTokenEnd(text, pos + prefix.size())) {
            replacement = diagnosticUserPathMask;
            return consumePathTail(text, pos + prefix.size());
        }
    }
    if (text[pos] == L'~' && pos + 1 < text.size() && isSlash(text[pos + 1])) {
        replacement = diagnosticUserPathMask;
        return consumePathTail(text, pos + 2);
    }

    // POSIX home/user paths: /home/<name>/..., /Users/<name>/...
    if (startsWithAsciiICase(text, pos, L"/home/") || startsWithAsciiICase(text, pos, L"/users/")) {
        const std::size_t prefixLen = startsWithAsciiICase(text, pos, L"/home/") ? 6 : 7;
        if (pos + prefixLen < text.size() && !isPathStop(text[pos + prefixLen])) {
            replacement = diagnosticUserPathMask;
            return consumePathTail(text, pos + prefixLen);
        }
    }

    // General UNC paths: \\server\share\... (exclude \\?\ and \\.\ already handled).
    if (pos + 2 < text.size() && text[pos] == L'\\' && text[pos + 1] == L'\\' &&
        text[pos + 2] != L'?' && text[pos + 2] != L'.' && !isSlash(text[pos + 2]) &&
        !isPathStop(text[pos + 2])) {
        std::size_t cursor = pos + 2;
        while (cursor < text.size() && !isSlash(text[cursor]) && !isPathStop(text[cursor])) {
            ++cursor;
        }
        if (cursor < text.size() && isSlash(text[cursor]) && cursor + 1 < text.size() &&
            !isPathStop(text[cursor + 1])) {
            replacement = diagnosticUncPathMask;
            return consumePathTail(text, cursor + 1);
        }
    }

    return 0;
}

inline std::wstring truncateText(std::wstring_view text, std::size_t maxLength) {
    if (text.size() <= maxLength) return std::wstring(text);
    if (maxLength <= 3) return std::wstring(text.substr(0, maxLength));
    std::size_t cut = maxLength - 3;
    // Avoid splitting a UTF-16 surrogate pair when wchar_t is 16-bit (Windows).
    if constexpr (sizeof(wchar_t) == 2) {
        if (cut > 0) {
            const auto code = static_cast<std::uint16_t>(text[cut - 1]);
            if (code >= 0xD800u && code <= 0xDBFFu) --cut;
        }
    }
    std::wstring out(text.substr(0, cut));
    out += L"...";
    return out;
}

inline std::wstring formatFixed(double value, int precision) {
    if (value == 0.0) value = 0.0; // Normalize -0.0.
    std::wostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed << std::setprecision(precision) << value;
    return stream.str();
}

inline std::wstring formatOptionalValue(const std::optional<double>& value, int precision,
    std::wstring_view unit, bool spaceBeforeUnit = true) {
    if (!value || !std::isfinite(*value)) return std::wstring(diagnosticUnmeasured);
    std::wstring out = formatFixed(*value, precision);
    if (!unit.empty()) {
        if (spaceBeforeUnit) out += L' ';
        out += unit;
    }
    return out;
}

inline std::wstring formatDisplayList(const std::vector<std::uint32_t>& values, std::wstring_view unit,
    bool includeScalePercent = false) {
    if (values.empty()) return std::wstring(diagnosticUnmeasured);
    std::wstring out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i > 0) out += L", ";
        out += std::to_wstring(values[i]);
        if (includeScalePercent) {
            const auto percent = static_cast<std::uint32_t>((static_cast<std::uint64_t>(values[i]) * 100u + 48u) / 96u);
            out += L" (" + std::to_wstring(percent) + L"%)";
        } else if (!unit.empty()) {
            out += L' ';
            out += unit;
        }
    }
    return out;
}

inline std::wstring formatResolutions(const std::vector<DiagnosticResolution>& resolutions) {
    if (resolutions.empty()) return std::wstring(diagnosticUnmeasured);
    std::wstring out;
    for (std::size_t i = 0; i < resolutions.size(); ++i) {
        if (i > 0) out += L", ";
        out += std::to_wstring(resolutions[i].width) + L"x" + std::to_wstring(resolutions[i].height);
    }
    return out;
}

} // namespace diagnostic_detail

// Normalizes newlines/control characters, masks Windows/POSIX user and UNC paths,
// collapses whitespace, and caps output length without leaking raw text.
inline std::wstring sanitizeDiagnosticText(std::wstring_view raw,
    std::size_t maxLength = diagnosticMaxTextLength) {
    if (raw.empty() || maxLength == 0) return {};

    // First replace control/format characters with spaces so path boundaries are clean
    // and injected newlines cannot forge Markdown structure.
    std::wstring normalized;
    normalized.reserve(raw.size());
    for (const wchar_t c : raw) {
        normalized.push_back(diagnostic_detail::isControlOrFormat(c) ? L' ' : c);
    }

    // Mask sensitive paths before collapsing spaces and truncating, so truncation
    // can never leave a partial unmasked username.
    std::wstring masked;
    masked.reserve(normalized.size());
    bool pendingSpace = false;
    for (std::size_t i = 0; i < normalized.size();) {
        std::wstring_view replacement;
        if (const std::size_t end = diagnostic_detail::matchSensitivePath(normalized, i, replacement);
            end > i) {
            if (pendingSpace && !masked.empty()) masked.push_back(L' ');
            pendingSpace = false;
            masked += replacement;
            i = end;
            continue;
        }
        const wchar_t c = normalized[i++];
        if (c == L' ') {
            pendingSpace = true;
            continue;
        }
        if (pendingSpace && !masked.empty()) masked.push_back(L' ');
        pendingSpace = false;
        masked.push_back(c);
    }

    return diagnostic_detail::truncateText(masked, maxLength);
}

// Sanitizes text for placement inside a Markdown table cell or inline code span.
inline std::wstring sanitizeDiagnosticCell(std::wstring_view raw,
    std::size_t maxLength = diagnosticMaxTextLength) {
    std::wstring cleaned = sanitizeDiagnosticText(raw, maxLength);
    for (wchar_t& c : cleaned) {
        if (c == L'|') c = L'/';
        else if (c == L'`') c = L'\'';
    }
    return cleaned;
}

inline std::wstring formatDiagnosticPluginState(const DiagnosticPlugin& plugin) {
    const std::wstring code = sanitizeDiagnosticCell(plugin.stateCode, diagnosticMaxCodeLength);
    std::wstring label;
    if (code == L"running") label = L"実行中";
    else if (code == L"starting") label = L"起動中";
    else if (code == L"idle") label = L"待機中";
    else if (code == L"recovering") label = L"再起動待機中";
    else if (code == L"failed") label = L"異常停止";
    else if (code == L"stopped") label = L"停止中";
    else if (code == L"disabled") label = L"無効";
    else if (!code.empty()) label = code;
    else label = plugin.running ? L"実行中" : L"停止中";

    if (plugin.busy) label += L"（高負荷）";
    return label;
}

inline std::wstring formatDiagnosticWaitReason(std::wstring_view rawReason) {
    const std::wstring code = sanitizeDiagnosticCell(rawReason, diagnosticMaxCodeLength);
    if (code.empty()) return L"なし";
    if (code == L"approval") return L"再承認待ち";
    if (code == L"missing") return L"フォルダー未検出";
    if (code == L"changed") return L"内容変更の再確認待ち";
    if (code == L"tooMany") return L"同時実行数の上限";
    if (code == L"restart_limited") return L"再開上限に到達";
    return code;
}

inline std::wstring formatDiagnosticReport(const DiagnosticSnapshot& snapshot) {
    using namespace diagnostic_detail;

    std::wostringstream out;
    out.imbue(std::locale::classic());

    out << L"# Luardex 診断レポート\n\n";
    out << L"> 共有前に内容を確認してください。"
        << L"通知本文・検索語・API キー・トークン・個人ローカルパス・ユーザー名・実行ファイルパスは含めません。\n";

    // Warnings section for unconfirmed recovery states, safe mode, or plugin issues.
    std::vector<std::wstring> warnings;
    if (!snapshot.recovery.guardConfirmed) {
        warnings.emplace_back(L"復旧ガードが未確認です。タスクバー復旧の動作を確認してください。");
    }
    if (snapshot.recovery.unverifiedJournal) {
        warnings.emplace_back(L"未確認の復旧記録（ジャーナル）が残っています。");
    }
    if (snapshot.recovery.pendingRestore) {
        warnings.emplace_back(L"保留中のタスクバー復旧があります。");
    }
    if (snapshot.safeMode) {
        warnings.emplace_back(L"セーフモードで起動中です。");
    }
    const bool hasPluginIssue = std::any_of(snapshot.plugins.begin(), snapshot.plugins.end(),
        [](const DiagnosticPlugin& p) {
            return p.busy || p.errors > 0 || p.timeouts > 0 ||
                !p.waitReason.empty() || !p.lastFailureCode.empty() ||
                p.stateCode == L"failed" || p.stateCode == L"recovering";
        });
    if (hasPluginIssue) {
        warnings.emplace_back(L"プラグインの待機・高負荷・エラー・停止があります（プラグイン欄を確認）。");
    }
    if (!warnings.empty()) {
        out << L"\n## 警告\n";
        for (const auto& warning : warnings) {
            out << L"- " << warning << L'\n';
        }
    }

    // Version & environment.
    const std::wstring appVersion = sanitizeDiagnosticCell(snapshot.appVersion, diagnosticMaxCodeLength);
    const std::wstring buildCommit = sanitizeDiagnosticCell(snapshot.buildCommit, diagnosticMaxCodeLength);
    const std::wstring osBuild = sanitizeDiagnosticCell(snapshot.osBuild, diagnosticMaxTextLength);

    out << L"\n## 環境・版情報\n";
    out << L"- アプリ版: " << (appVersion.empty() ? std::wstring(diagnosticUnmeasured) : (L"`" + appVersion + L"`")) << L'\n';
    out << L"- ビルドコミット: " << (buildCommit.empty() ? std::wstring(diagnosticUnmeasured) : (L"`" + buildCommit + L"`")) << L'\n';
    out << L"- OS ビルド: " << (osBuild.empty() ? std::wstring(diagnosticUnmeasured) : (L"`" + osBuild + L"`")) << L'\n';
    out << L"- 起動モード: " << (snapshot.safeMode ? L"セーフモード" : L"通常") << L'\n';
    out << L"- プロファイル: " << (snapshot.devProfile ? L"開発プロファイル" : L"製品プロファイル") << L'\n';

    // Display topology (no device paths or serial numbers).
    out << L"\n## 画面構成\n";
    out << L"- モニター数: " << snapshot.display.monitorCount << L'\n';
    out << L"- 解像度: " << formatResolutions(snapshot.display.resolutions) << L'\n';
    out << L"- DPI: " << formatDisplayList(snapshot.display.dpiValues, L"", true) << L'\n';
    out << L"- リフレッシュレート: " << formatDisplayList(snapshot.display.refreshRatesHz, L"Hz") << L'\n';

    // Recovery state.
    const std::wstring lastRestore = sanitizeDiagnosticCell(
        snapshot.recovery.lastRestoreResultCode, diagnosticMaxCodeLength);
    out << L"\n## 復旧状態\n";
    out << L"- 復旧ガード: " << (snapshot.recovery.guardConfirmed ? L"確認済み" : L"未確認") << L'\n';
    out << L"- 保留中の復旧: " << (snapshot.recovery.pendingRestore ? L"あり" : L"なし") << L'\n';
    out << L"- 標準タスクバー非表示: " << (snapshot.recovery.taskbarHidden ? L"はい" : L"いいえ") << L'\n';
    out << L"- Explorer 再起動回数: " << snapshot.recovery.explorerRestartCount << L'\n';
    out << L"- 未確認の復旧記録: " << (snapshot.recovery.unverifiedJournal ? L"あり（要確認）" : L"なし") << L'\n';
    out << L"- 直近の復旧結果コード: " << (lastRestore.empty() ? L"なし" : (L"`" + lastRestore + L"`")) << L'\n';

    // Performance summary.
    const std::wstring cpuDenominator = sanitizeDiagnosticCell(
        snapshot.performance.cpuDenominator, diagnosticMaxCodeLength);
    const std::wstring effectiveDenominator = cpuDenominator.empty()
        ? std::wstring(diagnosticDefaultCpuDenominator)
        : cpuDenominator;

    std::wstring sampleCondition = std::wstring(diagnosticUnmeasured);
    if (snapshot.performance.idleSampleSeconds &&
        std::isfinite(*snapshot.performance.idleSampleSeconds) &&
        *snapshot.performance.idleSampleSeconds > 0.0) {
        sampleCondition = L"アイドル計測 " + formatFixed(*snapshot.performance.idleSampleSeconds, 1) + L" 秒";
    }

    out << L"\n## 性能サマリ\n";
    out << L"- 集計範囲: 本体・復旧ガードの読み取り専用スナップショット（追加プラグインは別欄）\n";
    out << L"- 計測条件: " << sampleCondition << L'\n';
    out << L"- 本体メモリ（PWS）: "
        << formatOptionalValue(snapshot.performance.processPwsMiB, 1, L"MiB") << L'\n';
    out << L"- 本体アイドル CPU: ";
    if (snapshot.performance.idleCpuPercent && std::isfinite(*snapshot.performance.idleCpuPercent)) {
        out << formatFixed(*snapshot.performance.idleCpuPercent, 1) << L"%（" << effectiveDenominator << L"）";
    } else {
        out << diagnosticUnmeasured;
    }
    out << L'\n';
    out << L"- 起動から実入力まで: "
        << formatOptionalValue(snapshot.performance.launchToInputMs, 1, L"ms") << L'\n';
    out << L"- カプセル最大フレーム間隔: "
        << formatOptionalValue(snapshot.performance.capsuleMaxFrameGapMs, 1, L"ms") << L'\n';
    out << L"- ランチャー初回表示: "
        << formatOptionalValue(snapshot.performance.launcherFirstOpenMs, 1, L"ms") << L'\n';

    // Plugins table.
    out << L"\n## プラグイン（" << snapshot.plugins.size() << L" 件）\n";
    if (snapshot.plugins.empty()) {
        out << L"有効または計測対象のプラグインはありません。\n";
    } else {
        out << L"| ID | 状態 | 待機理由 | CPU（1 コア比） | メモリ（Private Bytes） | プロセス数 | 応答（平均 / P95 ms） | 通信 | 時間切れ | エラー | 起動 | 稼働時間 | 直近の失敗コード |\n";
        out << L"| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |\n";
        for (const auto& plugin : snapshot.plugins) {
            const std::wstring id = sanitizeDiagnosticCell(plugin.id, diagnosticMaxIdLength);
            const std::wstring state = formatDiagnosticPluginState(plugin);
            const std::wstring wait = formatDiagnosticWaitReason(plugin.waitReason);
            const std::wstring failure = sanitizeDiagnosticCell(
                plugin.lastFailureCode, diagnosticMaxCodeLength);

            std::wstring cpuText;
            std::wstring memText;
            std::wstring uptimeText;
            if (!plugin.running) {
                cpuText = L"未実行";
                memText = L"—";
                uptimeText = L"—";
            } else if (!plugin.memoryBytes) {
                cpuText = L"計測中";
                memText = L"計測中";
                uptimeText = std::to_wstring(plugin.uptimeMs / 60000ull) + L" 分";
            } else {
                cpuText = std::isfinite(plugin.cpuPercent)
                    ? (formatFixed(plugin.cpuPercent, 1) + L"%")
                    : std::wstring(diagnosticUnmeasured);
                memText = formatFixed(static_cast<double>(plugin.memoryBytes) / (1024.0 * 1024.0), 1) + L" MiB";
                uptimeText = std::to_wstring(plugin.uptimeMs / 60000ull) + L" 分";
            }

            std::wstring responseText;
            if (plugin.p95Us > 0 || plugin.avgUs > 0) {
                responseText = formatFixed(static_cast<double>(plugin.avgUs) / 1000.0, 1) +
                    L" / " + formatFixed(static_cast<double>(plugin.p95Us) / 1000.0, 1);
            } else {
                responseText = std::wstring(diagnosticUnmeasured);
            }

            out << L"| `" << (id.empty() ? L"unknown" : id) << L"`"
                << L" | " << state
                << L" | " << wait
                << L" | " << cpuText
                << L" | " << memText
                << L" | " << plugin.processes
                << L" | " << responseText
                << L" | " << plugin.messages
                << L" | " << plugin.timeouts
                << L" | " << plugin.errors
                << L" | " << plugin.starts
                << L" | " << uptimeText
                << L" | " << (failure.empty() ? L"なし" : (L"`" + failure + L"`"))
                << L" |\n";
        }
    }

    // Measurement units explanation.
    out << L"\n## 計測単位の説明\n";
    out << L"- 本体 CPU: " << effectiveDenominator;
    if (effectiveDenominator != diagnosticDefaultCpuDenominator) {
        out << L"（既定表記: " << diagnosticDefaultCpuDenominator << L"）";
    }
    out << L'\n';
    out << L"- プラグイン CPU: 1 コア比（直近サンプル）\n";
    out << L"- 本体メモリ: PWS（Private Working Set、1 MiB = 1024 × 1024 bytes）\n";
    out << L"- プラグインメモリ: Private Bytes（MiB 換算表示、1 MiB = 1024 × 1024 bytes）\n";
    out << L"- 応答時間: 直近最大 64 件の平均 / P95（ms）\n";
    out << L"- 未計測の項目は `0` と区別して「未計測」と表示します。\n";

    return out.str();
}

} // namespace dx
