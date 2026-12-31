#include "update/process_platform.h"
#include "update/health_deadline.h"
#include "app/lifetime.h"
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <algorithm>

namespace dx::update {
namespace fs = std::filesystem;
namespace {
struct Handle {
    HANDLE value{};
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};
std::wstring programOf(HANDLE process) {
    std::wstring path(32768, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &size)) return {};
    path.resize(size);
    return path;
}
std::wstring longForm(const fs::path& path) {
    std::wstring result(32768, L'\0');
    const DWORD size = GetLongPathNameW(path.c_str(), result.data(), static_cast<DWORD>(result.size()));
    if (!size || size >= result.size()) return path.wstring();
    result.resize(size);
    return result;
}
bool below(const std::wstring& program, const std::wstring& directory) {
    return program.size() > directory.size() && program[directory.size()] == L'\\' &&
        CompareStringOrdinal(program.c_str(), static_cast<int>(directory.size()), directory.c_str(),
            static_cast<int>(directory.size()), TRUE) == CSTR_EQUAL;
}
// The application passes its working folder on to what is opened from the Dock, and a folder in use cannot be removed.
// So it is not one that an update or the uninstaller takes away, but the user's own, as in a program the shell starts.
fs::path workingFolder() {
    PWSTR text{};
    fs::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &text))) result = text;
    CoTaskMemFree(text);
    if (!result.empty()) return result;
    wchar_t system[MAX_PATH]{};
    const UINT size = GetSystemDirectoryW(system, MAX_PATH);
    return size && size < MAX_PATH ? fs::path(system) : fs::path{};
}
bool start(const fs::path& program, const std::vector<std::wstring>& arguments, PROCESS_INFORMATION& child) {
    std::wstring command;
    appendArgument(command, program.wstring());
    for (const auto& argument : arguments) appendArgument(command, argument);
    STARTUPINFOW startup{sizeof(startup)};
    const auto folder = workingFolder();
    return CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
        folder.empty() ? nullptr : folder.c_str(), &startup, &child) != FALSE;
}
std::wstring randomToken() {
    unsigned char bytes[16]{};
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return {};
    std::wstring token;
    for (const auto byte : bytes) { wchar_t digits[3]; swprintf_s(digits, L"%02x", byte); token += digits; }
    return token;
}
// The main window of one process, if it has one of the class.
HWND windowOf(DWORD process, const std::wstring& windowClass) {
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, windowClass.c_str(), nullptr)) != nullptr;) {
        DWORD owner{};
        GetWindowThreadProcessId(window, &owner);
        if (owner == process) return window;
    }
    return nullptr;
}
}
void appendArgument(std::wstring& command, const std::wstring& argument) {
    if (!command.empty()) command += L' ';
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        command += argument;
        return;
    }
    command += L'"';
    size_t slashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') { ++slashes; continue; }
        // Backslashes count only before a quote, where each has to be doubled.
        command.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        command += c;
    }
    command.append(slashes * 2, L'\\');
    command += L'"';
}
std::wstring listedKey(bool development) {
    return std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\") + (development ? L"Luardex Dev" : L"Luardex");
}
bool listVersion(const std::wstring& key, const fs::path& root, const std::wstring& version) {
    const auto text = [&](const wchar_t* name) {
        std::wstring value(32768, L'\0');
        DWORD size = static_cast<DWORD>(value.size() * sizeof(wchar_t));
        if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, value.data(), &size)) return std::wstring{};
        value.resize(size / sizeof(wchar_t) - 1);
        return value;
    };
    const auto location = text(L"InstallLocation");
    if (location.empty() || root.empty() || version.empty()) return true;
    if (CompareStringOrdinal(longForm(location).c_str(), -1, longForm(root).c_str(), -1, TRUE) != CSTR_EQUAL) return true;
    if (text(L"DisplayVersion") == version) return true;
    return RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), L"DisplayVersion", REG_SZ, version.c_str(),
        static_cast<DWORD>((version.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
std::vector<unsigned long> processesBelow(const fs::path& directory) {
    std::vector<unsigned long> result;
    const auto root = longForm(directory);
    Handle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)};
    if (snapshot.value == INVALID_HANDLE_VALUE) return result;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more = Process32FirstW(snapshot.value, &entry); more; more = Process32NextW(snapshot.value, &entry)) {
        if (entry.th32ProcessID == GetCurrentProcessId()) continue;
        Handle process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID)};
        if (process.value && below(longForm(programOf(process.value)), root)) result.push_back(entry.th32ProcessID);
    }
    return result;
}
bool ProcessPlatform::stop(std::wstring& error) {
    // Only a copy of this installation is closed: a portable copy elsewhere shares the single-instance mutex.
    // Checked on the very window that is about to be closed, which may appear only during the wait.
    bool elsewhere = false;
    const auto matches = [&](HWND window) {
        DWORD id{};
        GetWindowThreadProcessId(window, &id);
        Handle owner{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id)};
        elsewhere = !owner.value || !below(longForm(programOf(owner.value)), longForm(options_.layout.root));
        return !elsewhere && (!options_.sameProfile || options_.sameProfile(window));
    };
    // The guard and any plugin leave shortly after the application, and a copy that was only just started may
    // still be about to make its window: it is asked again until nothing is left. Nothing is terminated here.
    const ULONGLONG deadline = GetTickCount64() + 2ull * options_.exitTimeout;
    for (;;) {
        const int closed = requestExit(options_.windowClass.c_str(), options_.mutex.c_str(), matches,
            options_.exitTimeout);
        if (closed) {
            error = elsewhere ? L"別の場所の Luardex が実行中です。終了してから実行してください"
                : closed == 4 ? L"別のプロファイルの Luardex が実行中です。終了してから実行してください"
                : L"Luardex の終了を確認できません。終了してから再試行してください";
            return false;
        }
        // This program itself runs from a version directory and is left out of the list.
        if (processesBelow(options_.layout.versions()).empty()) break;
        if (GetTickCount64() >= deadline) {
            // The application has left; show the taskbar even though something else lingers.
            if (options_.restoreShell) options_.restoreShell();
            error = L"Luardex の関連プログラムがまだ実行中です";
            return false;
        }
        Sleep(50);
    }
    if (options_.restoreShell && !options_.restoreShell()) {
        error = L"標準タスクバーの復旧を確認できないため中止しました";
        return false;
    }
    return true;
}
bool ProcessPlatform::probe(const fs::path& program, std::wstring& error) {
    const auto token = randomToken();
    Handle healthy{token.empty() ? nullptr : CreateEventW(nullptr, TRUE, FALSE, healthEventName(token).c_str())};
    if (!healthy.value) { error = L"起動確認を準備できません"; return false; }
    auto arguments = options_.arguments;
    arguments.push_back(healthOption);
    arguments.push_back(token);
    PROCESS_INFORMATION child{};
    if (!start(program, arguments, child)) { error = L"起動できません"; return false; }
    Handle process{child.hProcess}, thread{child.hThread};
    HANDLE wait[]{healthy.value, process.value};
    const HealthDeadline deadline{GetTickCount64() + options_.healthTimeout};
    const DWORD result = WaitForMultipleObjects(2, wait, FALSE, options_.healthTimeout);
    bool ok = result == WAIT_OBJECT_0 && WaitForSingleObject(process.value, 0) == WAIT_TIMEOUT;
    if (ok && !options_.windowClass.empty()) {
        // The signal says start-up finished; this says the window still answers.
        const HWND window = windowOf(child.dwProcessId, options_.windowClass);
        const DWORD timeout = deadline.replyTimeout(GetTickCount64());
        DWORD_PTR reply{};
        ok = window && timeout && SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, timeout, &reply);
    }
    const auto finished = GetTickCount64();
    if (ok && deadline.onTime(finished)) return true;
    error = result == WAIT_TIMEOUT || finished >= deadline.end
        ? L"起動の確認が時間内にありませんでした" : L"起動の途中で終了したか、応答がありません";
    // This process is one this run started, and it is being given up. Its guard restores the taskbar.
    const HWND window = windowOf(child.dwProcessId, options_.windowClass);
    if (window) PostMessageW(window, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(process.value, window ? options_.exitTimeout : 0) != WAIT_OBJECT_0) {
        TerminateProcess(process.value, 1);
        WaitForSingleObject(process.value, options_.exitTimeout);
    }
    return false;
}
bool ProcessPlatform::launch(const fs::path& program) {
    // A second copy would exit at once; started while the first is closing, it could appear unasked.
    if (const HANDLE running = OpenMutexW(SYNCHRONIZE, FALSE, options_.mutex.c_str())) {
        CloseHandle(running);
        return true;
    }
    PROCESS_INFORMATION child{};
    if (!start(program, options_.arguments, child)) return false;
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return true;
}
}
