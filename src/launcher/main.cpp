// The installed <root>\Luardex.exe: the one path that shortcuts and automatic start use. It starts the
// version that install.state names, hands on the command line, and before a normal start finishes an
// update that was cut short. Kept small; only the installer replaces it.
#include "update/files.h"
#include "update/layout.h"
#include <windows.h>
#include <shellapi.h>
#include <string>

namespace {
using namespace dx::update;
namespace fs = std::filesystem;

// Everything after the program name, as it was typed.
const wchar_t* commandTail() {
    const wchar_t* p = GetCommandLineW();
    if (*p == L'"') { for (++p; *p && *p != L'"'; ++p); if (*p) ++p; }
    else while (*p && *p != L' ' && *p != L'\t') ++p;
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}
DWORD run(const fs::path& program, const std::wstring& arguments, bool wait) {
    std::wstring command = L"\"" + program.wstring() + L"\"";
    if (!arguments.empty()) command += L' ' + arguments;
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child))
        return 1;
    DWORD code{};
    if (wait) {
        WaitForSingleObject(child.hProcess, INFINITE);
        if (!GetExitCodeProcess(child.hProcess, &code)) code = 1;
    }
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return code;
}
// An updater at work holds this mutex; its transaction is not interrupted.
bool updaterRunning() {
    const HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\Luardex.Updater");
    if (!mutex) return GetLastError() != ERROR_FILE_NOT_FOUND;
    CloseHandle(mutex);
    return true;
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
        if (argument == L"--exit" || argument == L"--restore-windows" || argument == L"--open" ||
            argument.starts_with(L"--diagnose")) command = true;
    }
    if (argv) LocalFree(argv);

    if (!command && !updaterRunning()) {
        const auto record = readRecord(layout.transactionState());
        const auto value = [&](const char* key) {
            const auto found = record.values.find(key);
            return found == record.values.end() ? std::wstring{} : found->second;
        };
        const auto step = value("step");
        const auto from = value("from");
        if (record.state == RecordState::present && step != L"completed" && step != L"failed" && versionName(from)) {
            const auto updater = layout.version(from) / L"LuardexUpdater.exe";
            if (fileExists(updater)) run(updater, development ? L"--dev-profile recover" : L"recover", true);
        }
    }
    const auto installation = readInstallation(layout);
    fs::path program;
    if (installation) {
        program = layout.version(installation->current) / L"Luardex.exe";
        if (!fileExists(program) && !installation->previous.empty())
            program = layout.version(installation->previous) / L"Luardex.exe";
    }
    if (program.empty() || !fileExists(program)) {
        MessageBoxW(nullptr, L"Luardex の本体が見つかりません。インストーラーの修復を実行してください。", L"Luardex",
            MB_OK | MB_ICONERROR);
        return 1;
    }
    return static_cast<int>(run(program, commandTail(), command));
}
