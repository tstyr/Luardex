#include "core/diagnostic_report.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>

namespace {

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "diagnostic report: %s\n", what);
    std::exit(1);
}

bool contains(std::wstring_view haystack, std::wstring_view needle) {
    return haystack.find(needle) != std::wstring_view::npos;
}

void checkFullReport() {
    dx::DiagnosticSnapshot snapshot;
    snapshot.appVersion = L"1.0.0-alpha.8";
    snapshot.buildCommit = L"f9afc2ac";
    snapshot.osBuild = L"Windows 11 24H2 (26100.2894)";
    snapshot.safeMode = false;
    snapshot.devProfile = false;
    snapshot.display.monitorCount = 2;
    snapshot.display.dpiValues = {144, 96};
    snapshot.display.refreshRatesHz = {144, 60};
    snapshot.display.resolutions = {{2560, 1440}, {1920, 1080}};
    snapshot.recovery.guardConfirmed = true;
    snapshot.recovery.pendingRestore = false;
    snapshot.recovery.taskbarHidden = true;
    snapshot.recovery.explorerRestartCount = 1;
    snapshot.recovery.unverifiedJournal = false;
    snapshot.recovery.lastRestoreResultCode = L"ok";
    snapshot.performance.processPwsMiB = 24.3;
    snapshot.performance.idleCpuPercent = 0.1;
    snapshot.performance.idleSampleSeconds = 60.0;
    snapshot.performance.cpuDenominator = L"全論理コア比";
    snapshot.performance.launchToInputMs = 412.5;
    snapshot.performance.capsuleMaxFrameGapMs = 18.2;
    snapshot.performance.launcherFirstOpenMs = 95.4;

    dx::DiagnosticPlugin weather;
    weather.id = L"weather";
    weather.stateCode = L"running";
    weather.running = true;
    weather.cpuPercent = 0.4;
    weather.memoryBytes = 8u * 1024u * 1024u + 512u * 1024u;
    weather.processes = 1;
    weather.avgUs = 1200;
    weather.p95Us = 2400;
    weather.messages = 42;
    weather.timeouts = 0;
    weather.errors = 0;
    weather.starts = 1;
    weather.uptimeMs = 12u * 60000u;
    snapshot.plugins.push_back(weather);

    const std::wstring report = dx::formatDiagnosticReport(snapshot);
    require(contains(report, L"# Luardex 診断レポート"), "title missing");
    require(!contains(report, L"## 警告"), "unexpected warning section for healthy snapshot");
    require(contains(report, L"## 環境・版情報"), "version section missing");
    require(contains(report, L"`1.0.0-alpha.8`"), "app version missing");
    require(contains(report, L"`f9afc2ac`"), "build commit missing");
    require(contains(report, L"Windows 11 24H2 (26100.2894)"), "os build missing");
    require(contains(report, L"## 画面構成"), "display section missing");
    require(contains(report, L"モニター数: 2"), "monitor count missing");
    require(contains(report, L"2560x1440, 1920x1080"), "resolutions missing");
    require(contains(report, L"144 (150%), 96 (100%)"), "dpi list missing");
    require(contains(report, L"144 Hz, 60 Hz"), "refresh list missing");
    require(contains(report, L"## 復旧状態"), "recovery section missing");
    require(contains(report, L"復旧ガード: 確認済み"), "guard confirmed missing");
    require(contains(report, L"標準タスクバー非表示: はい"), "taskbar hidden missing");
    require(contains(report, L"Explorer 再起動回数: 1"), "explorer restart count missing");
    require(contains(report, L"未確認の復旧記録: なし"), "journal verified missing");
    require(contains(report, L"## 性能サマリ"), "performance section missing");
    require(contains(report, L"アイドル計測 60.0 秒"), "sample condition missing");
    require(contains(report, L"24.3 MiB"), "pws missing");
    require(contains(report, L"0.1%（全論理コア比）"), "host cpu denominator missing");
    require(contains(report, L"412.5 ms"), "launch to input missing");
    require(contains(report, L"18.2 ms"), "capsule gap missing");
    require(contains(report, L"95.4 ms"), "launcher first open missing");
    require(contains(report, L"## プラグイン（1 件）"), "plugin count missing");
    require(contains(report, L"| `weather` | 実行中 | なし | 0.4% | 8.5 MiB | 1 | 1.2 / 2.4 | 42 | 0 | 0 | 1 | 12 分 | なし |"),
        "plugin row mismatch");
    require(contains(report, L"## 計測単位の説明"), "units section missing");
    require(contains(report, L"プラグイン CPU: 1 コア比"), "plugin cpu unit missing");
    require(contains(report, L"本体メモリ: PWS"), "host memory unit missing");
    require(contains(report, L"プラグインメモリ: Private Bytes"), "plugin memory unit missing");
    require(contains(report, L"直近最大 64 件の平均 / P95"), "response window explanation missing");
}

void checkUnmeasuredVsZero() {
    dx::DiagnosticSnapshot missing;
    missing.recovery.guardConfirmed = true;
    const std::wstring report = dx::formatDiagnosticReport(missing);

    require(contains(report, L"アプリ版: 未計測"), "empty version should be unmeasured");
    require(contains(report, L"解像度: 未計測"), "empty resolutions should be unmeasured");
    require(contains(report, L"DPI: 未計測"), "empty dpi should be unmeasured");
    require(contains(report, L"リフレッシュレート: 未計測"), "empty refresh rates should be unmeasured");
    require(contains(report, L"計測条件: 未計測"), "empty sample seconds should be unmeasured");
    require(contains(report, L"本体メモリ（PWS）: 未計測"), "nullopt pws should be unmeasured");
    require(contains(report, L"本体アイドル CPU: 未計測"), "nullopt cpu should be unmeasured");
    require(contains(report, L"起動から実入力まで: 未計測"), "nullopt launch should be unmeasured");
    require(contains(report, L"カプセル最大フレーム間隔: 未計測"), "nullopt capsule gap should be unmeasured");
    require(contains(report, L"ランチャー初回表示: 未計測"), "nullopt launcher should be unmeasured");
    require(contains(report, L"有効または計測対象のプラグインはありません。"), "empty plugins text missing");

    // Non-finite numbers must also render as unmeasured, while 0.0 renders as 0.0.
    dx::DiagnosticSnapshot nonFinite;
    nonFinite.recovery.guardConfirmed = true;
    nonFinite.performance.processPwsMiB = std::numeric_limits<double>::quiet_NaN();
    nonFinite.performance.idleCpuPercent = 0.0;
    nonFinite.performance.launchToInputMs = std::numeric_limits<double>::infinity();
    nonFinite.performance.capsuleMaxFrameGapMs = -0.0;
    const std::wstring nonFiniteReport = dx::formatDiagnosticReport(nonFinite);
    require(contains(nonFiniteReport, L"本体メモリ（PWS）: 未計測"), "NaN pws should be unmeasured");
    require(contains(nonFiniteReport, L"本体アイドル CPU: 0.0%（全論理コア比）"), "0.0 cpu must not be unmeasured");
    require(contains(nonFiniteReport, L"起動から実入力まで: 未計測"), "Inf launch should be unmeasured");
    require(contains(nonFiniteReport, L"カプセル最大フレーム間隔: 0.0 ms"), "-0.0 should normalize to 0.0");
}

void checkWarningsAndSafeMode() {
    dx::DiagnosticSnapshot risky;
    risky.safeMode = true;
    risky.devProfile = true;
    risky.recovery.guardConfirmed = false;
    risky.recovery.unverifiedJournal = true;
    risky.recovery.pendingRestore = true;
    risky.recovery.lastRestoreResultCode = L"space_pending";
    const std::wstring report = dx::formatDiagnosticReport(risky);

    require(contains(report, L"## 警告"), "warning section missing");
    require(contains(report, L"復旧ガードが未確認です"), "unconfirmed guard warning missing");
    require(contains(report, L"未確認の復旧記録（ジャーナル）が残っています"), "journal warning missing");
    require(contains(report, L"保留中のタスクバー復旧があります"), "pending restore warning missing");
    require(contains(report, L"セーフモードで起動中です"), "safe mode warning missing");
    require(contains(report, L"起動モード: セーフモード"), "safe mode field missing");
    require(contains(report, L"プロファイル: 開発プロファイル"), "dev profile field missing");
    require(contains(report, L"復旧ガード: 未確認"), "recovery guard unconfirmed field missing");
    require(contains(report, L"未確認の復旧記録: あり（要確認）"), "journal unverified field missing");
    require(contains(report, L"直近の復旧結果コード: `space_pending`"), "restore code missing");
}

void checkMultiplePlugins() {
    dx::DiagnosticSnapshot snapshot;
    snapshot.recovery.guardConfirmed = true;

    dx::DiagnosticPlugin busyPlugin;
    busyPlugin.id = L"heavy-widget";
    busyPlugin.stateCode = L"running";
    busyPlugin.running = true;
    busyPlugin.busy = true;
    busyPlugin.cpuPercent = 72.5;
    busyPlugin.memoryBytes = 32u * 1024u * 1024u;
    busyPlugin.processes = 2;
    busyPlugin.avgUs = 8500;
    busyPlugin.p95Us = 19200;
    busyPlugin.messages = 1000;
    busyPlugin.timeouts = 2;
    busyPlugin.errors = 3;
    busyPlugin.starts = 4;
    busyPlugin.uptimeMs = 5u * 60000u;
    busyPlugin.lastFailureCode = L"timeout";
    snapshot.plugins.push_back(busyPlugin);

    dx::DiagnosticPlugin waitingPlugin;
    waitingPlugin.id = L"pending-ext";
    waitingPlugin.stateCode = L"failed";
    waitingPlugin.waitReason = L"approval";
    waitingPlugin.running = false;
    waitingPlugin.starts = 1;
    waitingPlugin.errors = 1;
    waitingPlugin.lastFailureCode = L"manifest_changed";
    snapshot.plugins.push_back(waitingPlugin);

    dx::DiagnosticPlugin measuringPlugin;
    measuringPlugin.id = L"starting-ext";
    measuringPlugin.stateCode = L"starting";
    measuringPlugin.running = true;
    measuringPlugin.memoryBytes = 0;
    snapshot.plugins.push_back(measuringPlugin);

    const std::wstring report = dx::formatDiagnosticReport(snapshot);
    require(contains(report, L"## 警告"), "plugin warning section missing");
    require(contains(report, L"プラグインの待機・高負荷・エラー・停止があります"), "plugin warning missing");
    require(contains(report, L"## プラグイン（3 件）"), "multiple plugin count missing");
    require(contains(report, L"実行中（高負荷）"), "busy marker missing");
    require(contains(report, L"| `pending-ext` | 異常停止 | 再承認待ち | 未実行 | — | 0 | 未計測 | 0 | 0 | 1 | 1 | — | `manifest_changed` |"),
        "waiting/stopped plugin row mismatch");
    require(contains(report, L"| `starting-ext` | 起動中 | なし | 計測中 | 計測中 | 0 | 未計測 | 0 | 0 | 0 | 0 | 0 分 | なし |"),
        "measuring plugin row mismatch");
}

// Waiting for a turn is not a fault, and what has no words here cannot become a mention or a picture on GitHub.
void checkPluginCodes() {
    dx::DiagnosticSnapshot snapshot;
    snapshot.recovery.guardConfirmed = true;
    dx::DiagnosticPlugin waiting;
    waiting.id = L"waiting";
    waiting.stateCode = L"idle";
    waiting.waitReason = L"budget";
    snapshot.plugins.push_back(waiting);
    waiting.waitReason = L"scene";
    snapshot.plugins.push_back(waiting);
    const std::wstring quiet = dx::formatDiagnosticReport(snapshot);
    require(!contains(quiet, L"## 警告"), "a plugin that waits its turn was a warning");
    require(contains(quiet, L"| 待機中 | 空き待ち |") && contains(quiet, L"| 待機中 | シーンによる休止 |"),
        "waiting reasons without words");

    waiting.stateCode = L"@someone";
    waiting.waitReason = L"<img src=x>";
    snapshot.plugins.push_back(waiting);
    snapshot.performance.idleCpuPercent = 1.0;
    snapshot.performance.cpuDenominator = L"@team";
    const std::wstring unknown = dx::formatDiagnosticReport(snapshot);
    require(contains(unknown, L"| `@someone` | `<img src=x>` |") && contains(unknown, L"1.0%（`@team`）"),
        "an unknown code was not in a code span");
}

void checkSanitization() {
    // Windows drive paths, slash variants, non-ASCII usernames, and extended prefix.
    const std::wstring win = dx::sanitizeDiagnosticText(
        L"open failed: C:\\Users\\alice\\AppData\\Local\\Luardex\\secret.json");
    require(!contains(win, L"alice") && !contains(win, L"secret.json") && contains(win, L"<user-path>"),
        "windows user path not masked");

    const std::wstring winSlash = dx::sanitizeDiagnosticText(
        L"path=D:/Users/山田太郎/Documents/notes.txt");
    require(!contains(winSlash, L"山田太郎") && !contains(winSlash, L"notes.txt") && contains(winSlash, L"<user-path>"),
        "windows forward-slash non-ascii user path not masked");

    const std::wstring extended = dx::sanitizeDiagnosticText(
        L"err \\\\?\\C:\\Users\\bob\\private\\file.bin (code 5)");
    require(!contains(extended, L"bob") && !contains(extended, L"file.bin") &&
        extended == L"err <user-path>",
        "extended windows path not masked to the end");

    const std::wstring bareUser = dx::sanitizeDiagnosticText(L"dir C:\\Users\\charlie");
    require(!contains(bareUser, L"charlie") && contains(bareUser, L"<user-path>"),
        "bare windows user directory not masked");

    // POSIX paths, env vars, tilde, and UNC paths.
    const std::wstring posixHome = dx::sanitizeDiagnosticText(L"loaded /home/carol/.config/app.ini");
    require(!contains(posixHome, L"carol") && !contains(posixHome, L"app.ini") && contains(posixHome, L"<user-path>"),
        "posix /home path not masked");

    const std::wstring posixUsers = dx::sanitizeDiagnosticText(L"file:///Users/dave/private/token");
    require(!contains(posixUsers, L"dave") && !contains(posixUsers, L"token") && contains(posixUsers, L"<user-path>"),
        "posix /Users path not masked");

    const std::wstring envPath = dx::sanitizeDiagnosticText(L"at %USERPROFILE%\\secrets\\k.pem and ~/foo/bar");
    require(!contains(envPath, L"secrets") && !contains(envPath, L"foo") && contains(envPath, L"<user-path>"),
        "env/tilde paths not masked");

    const std::wstring unc = dx::sanitizeDiagnosticText(L"share \\\\myserver\\secretshare\\doc.txt");
    require(!contains(unc, L"myserver") && !contains(unc, L"secretshare") && contains(unc, L"<unc-path>"),
        "unc path not masked");

    // Names with spaces and signs, other ways to write a path, and accounts: nothing of them is left.
    for (const std::wstring_view text : {
             L"C:\\Users\\Alice Smith\\AppData\\x.log", L"c:\\USERS\\Alice\\x", L"\\\\?\\C:\\Users\\Al Smith\\x",
             L"C:\\Users\\Al'Smith\\x.log", L"C:\\Users\\Al,Smith\\x", L"C:\\Users\\Al;Smith\\x", L"C:\\Users\\Al) Smith]\\x",
             L"'C:\\Users\\Al Smith\\x'", L"C:\\Documents and Settings\\Al Smith\\x", L"D:\\Profiles\\alice\\x",
             L"\\Device\\HarddiskVolume3\\Users\\alice\\x", L"\\\\?\\Volume{1234}\\Users\\alice\\x", L"\\Users\\alice\\x",
             L"C:\\Windows\\..\\Users\\alice\\x", L"/mnt/c/Users/alice/x", L"/c/Users/alice/x", L"/var/home/alice/x",
             L"Users/alice/x", L"errorC:\\Users\\alice\\x", L"C:/Users/Al Smith/x", L"file:///C:/Users/Al%20Smith/x",
             L"~alice/x", L"$env:USERPROFILE\\alice\\x", L"${HOME}/alice/x", L"%OneDrive%\\alice\\x", L"COMPUTER\\alice"}) {
        const auto masked = dx::sanitizeDiagnosticText(L"at " + std::wstring(text));
        require(masked == L"at <user-path>" || masked == L"at '<user-path>", "a path was not masked as a whole");
    }
    for (const std::wstring_view text : {L"\\\\server\\My Share\\alice\\x", L"//server/share/alice/x",
             L"\\\\?\\UNC\\server\\My Share\\alice"})
        require(dx::sanitizeDiagnosticText(text) == L"<unc-path>", "a network path was not masked as a whole");
    // Quoted, the path ends where the quotation does, and one after it is masked as well.
    require(dx::sanitizeDiagnosticText(L"copy \"C:\\Users\\Al Smith\\x\" to \"\\\\server\\My Share\\x\" failed (5)") ==
        L"copy \"<user-path>\" to \"<unc-path>\" failed (5)", "what follows a quoted path was not kept");
    require(dx::sanitizeDiagnosticText(L"\"C:\\Users\\Al Smith\\x") == L"\"<user-path>", "a quotation left open");
    // What only looks a little like a path stays.
    for (const std::wstring_view text : {L"n/a", L"1 / 2", L"5% of 20%", L"0x80070005: denied", L"$5", L"io.github.luardex.clock",
             L"Windows 11 24H2 (26100.2894)"})
        require(dx::sanitizeDiagnosticText(text) == text, "text without a path was changed");

    // Half of a character that UTF-16 writes in two is not kept, however short the limit.
    if constexpr (sizeof(wchar_t) == 2) {
        const std::wstring faces = L"\U0001F600\U0001F600\U0001F600\U0001F600";
        for (std::size_t limit = 1; limit < faces.size(); ++limit) {
            const auto cut = dx::sanitizeDiagnosticText(faces, limit);
            const auto kept = cut.find_last_not_of(L'.');
            require(cut.size() <= limit && (kept == std::wstring::npos || (cut[kept] & 0xFC00) == 0xDC00),
                "a surrogate pair was split");
        }
    }

    // Newline / control character / bidi / Markdown table injection.
    const std::wstring injected = dx::sanitizeDiagnosticText(
        L"ok\r\n## Fake Section\n\t\x1B[31mred\u202E | cell `code`");
    require(!contains(injected, L"\n") && !contains(injected, L"\r") && !contains(injected, L"\t"),
        "control whitespace not normalized");
    require(injected.find(static_cast<wchar_t>(0x1B)) == std::wstring::npos, "ESC not stripped");
    require(injected.find(static_cast<wchar_t>(0x202E)) == std::wstring::npos, "bidi override not stripped");

    const std::wstring cell = dx::sanitizeDiagnosticCell(L"a|b\nc`d");
    require(!contains(cell, L"|") && !contains(cell, L"`") && !contains(cell, L"\n"),
        "markdown cell delimiters not escaped");

    // Length cap must happen after masking, so usernames never leak through truncation.
    const std::wstring longPath = L"prefix \"C:\\Users\\very_long_username_value\\subfolder\\file.log\" " +
        std::wstring(300, L'x');
    const std::wstring capped = dx::sanitizeDiagnosticText(longPath, 40);
    require(capped.size() <= 40, "sanitized text exceeded max length");
    require(!contains(capped, L"very_long_username_value"), "username leaked after truncation");
    require(contains(capped, L"<user-path>") && capped.ends_with(L"..."), "masked long path missing ellipsis");

    // Report-level check that injected plugin failure/id cannot leak path or break structure.
    dx::DiagnosticSnapshot snapshot;
    snapshot.recovery.guardConfirmed = true;
    dx::DiagnosticPlugin bad;
    bad.id = L"evil|id\n## Fake";
    bad.stateCode = L"failed";
    bad.waitReason = L"C:\\Users\\alice\\secret";
    bad.lastFailureCode = L"cannot open /home/bob/key.pem\n# Inject";
    snapshot.plugins.push_back(bad);
    const std::wstring report = dx::formatDiagnosticReport(snapshot);
    require(!contains(report, L"alice") && !contains(report, L"bob") && !contains(report, L"key.pem"),
        "report leaked user path");
    require(contains(report, L"| `<user-path>` |"), "an unknown reason is not in a code span");
    require(!contains(report, L"\n## Fake") && !contains(report, L"\n# Inject"),
        "report allowed markdown heading injection");
}

} // namespace

int main() {
    checkFullReport();
    checkUnmeasuredVsZero();
    checkWarningsAndSafeMode();
    checkMultiplePlugins();
    checkPluginCodes();
    checkSanitization();
    return 0;
}
