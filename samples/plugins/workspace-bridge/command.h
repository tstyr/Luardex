#pragma once
// Runs another program and reads what it prints, and says whether a program runs. Used by this sample and by
// everything-search and obs-status. There is no command interpreter: the program is named by its full path, and
// what it is given is its command line alone.
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bridge {
// "C:\...": neither relative nor on a share of the network.
inline bool onDrive(std::wstring_view path) {
    return path.size() > 3 && ((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z')) &&
        path[1] == L':' && path[2] == L'\\';
}

inline bool isFile(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// A program of that file name in a folder of PATH. The current folder and the plugin's own are not searched,
// as Windows would for a bare name, and neither are entries of PATH that are not full paths on a drive.
inline std::optional<std::wstring> findProgram(std::wstring_view name) {
    const DWORD needed = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (!needed) return std::nullopt;
    std::wstring path(needed, L'\0');
    const DWORD written = GetEnvironmentVariableW(L"PATH", path.data(), needed);
    if (!written || written >= needed) return std::nullopt;
    path.resize(written);
    for (size_t from = 0; from < path.size();) {
        const size_t end = std::min(path.find(L';', from), path.size());
        std::wstring folder = path.substr(from, end - from);
        from = end + 1;
        std::erase(folder, L'"');
        if (!onDrive(folder)) continue;
        if (folder.back() != L'\\') folder += L'\\';
        folder += name;
        if (isFile(folder)) return folder;
    }
    return std::nullopt;
}

struct Printed {
    enum class End { done, notStarted, timedOut, tooLarge };
    End end = End::notStarted;
    DWORD exitCode = 0; // With done.
    std::string output; // The whole of standard output, with done only.
};

class OwnedHandle {
public:
    OwnedHandle() = default;
    explicit OwnedHandle(HANDLE handle) : value(handle == INVALID_HANDLE_VALUE ? nullptr : handle) {}
    ~OwnedHandle() { close(); }
    OwnedHandle(const OwnedHandle&) = delete;
    OwnedHandle& operator=(const OwnedHandle&) = delete;
    void close() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = nullptr;
    }
    HANDLE value = nullptr;
};

// Runs program, a full path, with arguments as the rest of its command line. It has at most milliseconds to end
// and to print at most `most` bytes; otherwise it is ended and nothing it printed is given out. Its standard
// input and error are NUL, and it inherits no other handle: the plugin's own output is the channel to the host.
// It stays in the plugin's job, so it counts against the plugin's limit of processes and memory.
inline Printed runProgram(const std::wstring& program, std::wstring_view arguments, DWORD milliseconds, size_t most) {
    Printed printed;
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE readEnd = nullptr, writeEnd = nullptr;
    if (!CreatePipe(&readEnd, &writeEnd, &inherit, 64 * 1024)) return printed;
    OwnedHandle from(readEnd), to(writeEnd);
    const HANDLE nulHandle = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &inherit, OPEN_EXISTING, 0, nullptr);
    if (nulHandle == INVALID_HANDLE_VALUE) return printed;
    OwnedHandle nothing(nulHandle);
    if (!SetHandleInformation(from.value, HANDLE_FLAG_INHERIT, 0)) return printed;

    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<std::byte> storage(size);
    const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!size || !InitializeProcThreadAttributeList(attributes, 1, 0, &size)) return printed;
    HANDLE inherited[]{nothing.value, to.value};
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = nothing.value;
    startup.StartupInfo.hStdOutput = to.value;
    startup.StartupInfo.hStdError = nothing.value;
    startup.lpAttributeList = attributes;
    std::wstring command = L"\"" + program + L"\" "; // Windows may write into it.
    command += arguments;
    PROCESS_INFORMATION child{};
    const bool started = UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
            sizeof(inherited), nullptr, nullptr) &&
        CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, TRUE,
            CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &child);
    DeleteProcThreadAttributeList(attributes);
    if (!started) return printed;
    CloseHandle(child.hThread);
    const OwnedHandle process(child.hProcess);
    to.close();

    // The pipe is emptied while waiting: a program with much to print would otherwise never end.
    const ULONGLONG deadline = GetTickCount64() + milliseconds;
    std::array<char, 16 * 1024> buffer{};
    for (;;) {
        const bool ended = WaitForSingleObject(process.value, 0) == WAIT_OBJECT_0;
        DWORD waiting = 0, read = 0;
        if (PeekNamedPipe(from.value, nullptr, 0, nullptr, &waiting, nullptr) && waiting) {
            if (!ReadFile(from.value, buffer.data(), std::min(waiting, static_cast<DWORD>(buffer.size())), &read,
                    nullptr)) break;
            printed.output.append(buffer.data(), read);
            if (printed.output.size() > most) {
                printed.end = Printed::End::tooLarge;
                break;
            }
        } else if (ended) {
            if (GetExitCodeProcess(process.value, &printed.exitCode)) printed.end = Printed::End::done;
            return printed;
        }
        if (GetTickCount64() >= deadline) {
            printed.end = Printed::End::timedOut;
            break;
        }
        if (!read) WaitForSingleObject(process.value, 5);
    }
    TerminateProcess(process.value, 1);
    WaitForSingleObject(process.value, 100);
    printed.output.clear();
    return printed;
}

// The ids of the running programs of that file name, in any case of letters.
inline std::vector<DWORD> runningPrograms(std::wstring_view name) {
    std::vector<DWORD> found;
    const OwnedHandle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.value) return found;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot.value, &entry); more; more = Process32NextW(snapshot.value, &entry))
        if (CompareStringOrdinal(entry.szExeFile, -1, name.data(), static_cast<int>(name.size()), TRUE) == CSTR_EQUAL)
            found.push_back(entry.th32ProcessID);
    return found;
}
}
