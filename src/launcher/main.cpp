// The installed <root>\Luardex.exe: the one path that shortcuts and automatic start use. It starts the
// version that install.state names, hands on the command line, and before a normal start finishes an
// update that was cut short. Kept small; only the installer replaces it.
#include "update/files.h"
#include "update/layout.h"
#include "update/settle.h"
#include <windows.h>
#include <shellapi.h>
#include <optional>
#include <string>

namespace {
using namespace dx::update;
namespace fs = std::filesystem;

constexpr wchar_t updaterMutex[] = L"Local\\Luardex.Updater"; // Held while an updater is at work.
// The application's main window (barClass); only one running means that --open is a mere message.
constexpr wchar_t applicationWindow[] = L"DesktopExtension.Bar";
// Longer than an update takes: stopping the old version and waiting for the new one to report.
constexpr DWORD settleLimit = 90000;

// Everything after the program name, as it was typed.
const wchar_t* commandTail() {
    const wchar_t* p = GetCommandLineW();
    if (*p == L'"') { for (++p; *p && *p != L'"'; ++p); if (*p) ++p; }
    else while (*p && *p != L' ' && *p != L'\t') ++p;
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}
// Its exit code, or nothing while it still runs after so many milliseconds. 0 does not wait.
std::optional<DWORD> run(const fs::path& program, const std::wstring& arguments, DWORD wait) {
    std::wstring command = L"\"" + program.wstring() + L"\"";
    if (!arguments.empty()) command += L' ' + arguments;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child))
        return 1;
    std::optional<DWORD> code{DWORD{0}};
    if (wait) {
        DWORD value{};
        if (WaitForSingleObject(child.hProcess, wait) == WAIT_TIMEOUT) code.reset();
        else code = GetExitCodeProcess(child.hProcess, &value) ? value : 1;
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return code;
}
// The version that an unfinished transaction returns to; empty when there is none.
std::wstring unfinished(const Layout& layout) {
    const auto record = readRecord(layout.transactionState());
    if (record.state != RecordState::present) return {};
    const auto value = [&](const char* key) {
        const auto found = record.values.find(key);
        return found == record.values.end() ? std::wstring{} : found->second;
    };
    const auto step = value("step");
    const auto from = value("from");
    return step != L"completed" && step != L"failed" && versionName(from) ? from : std::wstring{};
}
// Waits for an updater that is switching versions, and has a cut-off transaction undone. False when an
// updater is still at work after the limit: starting a version then could undo its health check.
bool settle(const Layout& layout, bool development) {
    std::wstring from;
    return settleUpdate<ULONGLONG>(settleLimit, [&] {
        from = unfinished(layout);
        return !from.empty();
    }, [](ULONGLONG most) {
        const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, updaterMutex);
        if (!mutex) return UpdaterWait::none;
        const DWORD waited = WaitForSingleObject(mutex, static_cast<DWORD>(most));
        const bool ended = waited == WAIT_OBJECT_0 || waited == WAIT_ABANDONED;
        if (ended) ReleaseMutex(mutex);
        CloseHandle(mutex); // The next updater must be able to create it anew.
        return ended ? UpdaterWait::ended : UpdaterWait::timeout;
    }, [&](ULONGLONG most) {
        const auto updater = layout.version(from) / L"LuardexUpdater.exe";
        if (!fileExists(updater)) return Recovery::missing;
        // One that goes on holds the mutex, so the next start waits for it instead of starting another.
        const auto code = run(updater, development ? L"--dev-profile recover" : L"recover", static_cast<DWORD>(most));
        return !code ? Recovery::running : *code == 4 ? Recovery::busy : Recovery::ended;
    }, [] { return GetTickCount64(); }, [](DWORD time) { Sleep(time); });
}
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    std::wstring own(32768, L'\0');
    own.resize(GetModuleFileNameW(nullptr, own.data(), static_cast<DWORD>(own.size())));
    const Layout layout{fs::path(own).parent_path()};

    int argc{};
    const auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool development = false, command = false;
    for (int i = 1; argv && i < argc; ++i) {
        const std::wstring_view argument = argv[i];
        if (argument == L"--dev-profile") development = true;
        // Commands whose exit code the caller waits for. They must work even when an update is pending.
        // --open starts the application when none runs, and is then a normal start.
        if (argument == L"--exit" || argument == L"--restore-windows" || argument == L"--activity" || argument.starts_with(L"--diagnose") ||
            (argument == L"--open" && FindWindowW(applicationWindow, nullptr))) command = true;
    }
    if (argv) LocalFree(argv);

    if (!command && !settle(layout, development)) {
        MessageBoxW(nullptr, L"Luardex を更新しています。しばらくしてから、もう一度起動してください。", L"Luardex",
            MB_OK | MB_ICONINFORMATION);
        return 1;
    }
    if (!command && settingsRestorePending(layout)) {
        MessageBoxW(nullptr, L"設定の復旧が完了していません。ファイルを閉じてから起動し直してください。"
            L"解決しない場合はインストーラーで修復してください。", L"Luardex", MB_OK | MB_ICONWARNING);
        return 3;
    }
    const auto installation = readInstallation(layout);
    fs::path program;
    // A recovery that could not finish leaves the switch half done: then only the version it returns to
    // has ever reported healthy.
    if (const auto from = command ? std::wstring{} : unfinished(layout); !from.empty())
        program = layout.version(from) / L"Luardex.exe";
    if (installation && !fileExists(program)) {
        program = layout.version(installation->current) / L"Luardex.exe";
        if (!fileExists(program) && !installation->previous.empty())
            program = layout.version(installation->previous) / L"Luardex.exe";
    }
    if (program.empty() || !fileExists(program)) {
        MessageBoxW(nullptr, L"Luardex の本体が見つかりません。最新の LuardexSetup.exe をダウンロードして実行してください。", L"Luardex",
            MB_OK | MB_ICONERROR);
        return 1;
    }
    return static_cast<int>(run(program, commandTail(), command ? INFINITE : 0).value_or(1));
}
