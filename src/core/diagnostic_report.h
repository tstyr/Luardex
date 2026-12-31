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

// What a path or an account name can directly follow.
inline bool isTokenBreak(wchar_t c) {
    return c == L' ' || c == L'"' || c == L'\'' || c == L'`' || c == L'=' || c == L',' || c == L';' ||
        c == L'(' || c == L'[' || c == L'{' || c == L'<' || c == L'>' || c == L'|';
}

inline std::size_t tokenStart(std::wstring_view text, std::size_t pos) {
    while (pos > 0 && !isTokenBreak(text[pos - 1])) --pos;
    return pos;
}

inline bool startsWithAsciiICase(std::wstring_view text, std::size_t pos, std::wstring_view prefix) {
    if (pos + prefix.size() > text.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (toAsciiLower(text[pos + i]) != toAsciiLower(prefix[i])) return false;
    }
    return true;
}

// Whether the character at pos shows that a path, an account name or a variable for a folder is written here.
inline bool isPathSign(std::wstring_view text, std::size_t pos) {
    const wchar_t c = text[pos];
    const wchar_t next = pos + 1 < text.size() ? text[pos + 1] : L' ';
    if (c == L'\\') return true; // C:\..., \\server\..., \Device\..., COMPUTER\account.
    if (c == L':') return next == L'/'; // C:/..., file:///...
    if (c == L'$') return isAsciiAlpha(next) || next == L'{'; // $HOME, ${HOME}, $env:USERPROFILE.
    if (c == L'%') { // %USERPROFILE%, not "5% of 20%".
        std::size_t end = pos + 1;
        while (end < text.size() && (isAsciiAlpha(text[end]) || text[end] == L'_')) ++end;
        return end > pos + 1 && end < text.size() && text[end] == L'%';
    }
    if (c != L'/' || next == L' ') return false;
    // /home/..., //server/... and ~/... begin with it; a relative path is known by its folder of users. "n/a" is none.
    const std::size_t start = tokenStart(text, pos);
    if (start == pos || text[start] == L'~') return true;
    for (const std::wstring_view folder : {L"users", L"home"}) {
        if (pos - start >= folder.size() && startsWithAsciiICase(text, pos - folder.size(), folder)) return true;
    }
    return false;
}

inline bool isUncPath(std::wstring_view text) {
    if (text.size() < 3 || !isSlash(text[0]) || !isSlash(text[1])) return false;
    if (text[2] != L'?' && text[2] != L'.') return true;
    return startsWithAsciiICase(text, 4, L"unc") && text.size() > 7 && isSlash(text[7]);
}

inline std::wstring truncateText(std::wstring_view text, std::size_t maxLength) {
    if (text.size() <= maxLength) return std::wstring(text);
    const std::size_t dots = maxLength > 3 ? 3 : 0;
    std::size_t cut = maxLength - dots;
    // Avoid splitting a UTF-16 surrogate pair when wchar_t is 16-bit (Windows).
    if constexpr (sizeof(wchar_t) == 2) {
        if (cut > 0) {
            const auto code = static_cast<std::uint16_t>(text[cut - 1]);
            if (code >= 0xD800u && code <= 0xDBFFu) --cut;
        }
    }
    std::wstring out(text.substr(0, cut));
    out.append(dots, L'.');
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

// Normalizes newlines/control characters, masks paths, collapses whitespace, and caps output length.
// Where a path ends cannot be told: names of users and folders hold spaces and most signs. So everything after the
// start of one is masked, up to the closing quotation mark when it is written in "...", which no path of Windows
// can hold. A name that stands alone is not recognized: give codes to the report, not messages of the system.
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
    const std::wstring_view text = normalized;
    for (std::size_t i = 0; i < text.size();) {
        std::size_t sign = i;
        while (sign < text.size() && !diagnostic_detail::isPathSign(text, sign)) ++sign;
        // Never before i: what was masked already ends there.
        const std::size_t start = sign < text.size() ? (std::max)(i, diagnostic_detail::tokenStart(text, sign)) : sign;
        masked += text.substr(i, start - i);
        if (sign == text.size()) break;
        masked += diagnostic_detail::isUncPath(text.substr(start)) ? diagnosticUncPathMask : diagnosticUserPathMask;
        i = start > 0 && text[start - 1] == L'"' ? (std::min)(text.find(L'"', sign), text.size()) : text.size();
    }

    // Collapse spaces, and none at either end.
    std::wstring collapsed;
    collapsed.reserve(masked.size());
    for (const wchar_t c : masked) {
        if (c != L' ' || (!collapsed.empty() && collapsed.back() != L' ')) collapsed.push_back(c);
    }
    if (!collapsed.empty() && collapsed.back() == L' ') collapsed.pop_back();

    return diagnostic_detail::truncateText(collapsed, maxLength);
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

// A code this report has no words for. In a code span GitHub makes no mention, link or picture of it.
inline std::wstring diagnosticCode(std::wstring_view code) {
    return L"`" + std::wstring(code) + L"`";
}

// The plugin waits for its turn and starts by itself: nothing is wrong.
inline bool isDiagnosticQuietWait(std::wstring_view reason) {
    return reason == L"budget" || reason == L"scene";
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
    else if (!code.empty()) label = diagnosticCode(code);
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
    if (code == L"budget") return L"空き待ち";
    if (code == L"scene") return L"シーンによる休止";
    return diagnosticCode(code);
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
                (!p.waitReason.empty() && !isDiagnosticQuietWait(p.waitReason)) || !p.lastFailureCode.empty() ||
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
    const std::wstring effectiveDenominator = cpuDenominator.empty() || cpuDenominator == diagnosticDefaultCpuDenominator
        ? std::wstring(diagnosticDefaultCpuDenominator)
        : diagnosticCode(cpuDenominator);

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
