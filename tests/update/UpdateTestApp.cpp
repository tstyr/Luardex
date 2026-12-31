// Stands in for Luardex in the update tests. mode.txt next to it says how it behaves:
//   healthy (or none)  starts, reports healthy, runs until its window is closed
//   crash              exits during start-up
//   hang               never reports
//   deaf               reports and then stops answering messages
//   late               each wait fits separately, but together they exceed the 4 s test deadline
// Copied as LuardexUpdater.exe it also stands in for the updater that the launcher runs to recover.
#include "update/files.h"
#include "update/process_platform.h"
#include <windows.h>
#include <shellapi.h>

using namespace dx::update;

namespace {
LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(window, message, wParam, lParam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    std::wstring own(32768, L'\0');
    own.resize(GetModuleFileNameW(nullptr, own.data(), static_cast<DWORD>(own.size())));
    const auto folder = std::filesystem::path(own).parent_path();
    const auto mode = readSmallFile(folder / L"mode.txt", 64).value_or("healthy");

    int argc{};
    const auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring token, record;
    for (int i = 1; argv && i < argc; ++i) {
        if (std::wstring_view(argv[i]) == healthOption && i + 1 < argc) token = argv[++i];
        else record += std::wstring(argv[i]) + L"\n";
    }
    if (record.find(L"recover") != std::wstring::npos) {
        const HANDLE file = CreateFileW((folder / L"recover.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        CloseHandle(file);
        return 0;
    }
    if (mode == "crash") return 3;
    // For the launcher test: what it was started with, and an exit code of its own.
    if (record.find(L"--exit") != std::wstring::npos) {
        const HANDLE file = CreateFileW((folder / L"arguments.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        const auto bytes = utf8(record);
        DWORD written{};
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        CloseHandle(file);
        return 7;
    }
    // The names of the test run that started this program (UpdateEngineScenario).
    wchar_t run[32]{};
    GetEnvironmentVariableW(L"LUARDEX_UPDATE_TEST", run, 32);
    const std::wstring mutexName = std::wstring(L"Local\\Luardex.UpdateTest.Instance.") + run;
    const std::wstring className = std::wstring(L"Luardex.UpdateTest.Window.") + run;
    const HANDLE single = CreateMutexW(nullptr, TRUE, mutexName.c_str());
    if (!single || GetLastError() == ERROR_ALREADY_EXISTS) return 4;
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = proc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = className.c_str();
    RegisterClassW(&windowClass);
    // Where it was started: what the application opens later is started there too, and holds the folder. Only for an
    // installed one, <root>\versions\<version>: elsewhere the file would land outside the folder of the test.
    if (const auto versions = folder.parent_path(); versions.filename() == L"versions") {
        std::wstring started(32768, L'\0');
        started.resize(GetCurrentDirectoryW(static_cast<DWORD>(started.size()), started.data()));
        if (const HANDLE file = CreateFileW((versions.parent_path().parent_path() / L"started-in.txt").c_str(), GENERIC_WRITE, 0,
                nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); file != INVALID_HANDLE_VALUE) {
            const auto bytes = utf8(started);
            DWORD written{};
            WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
            CloseHandle(file);
        }
    }
    // Never shown: a top-level window that FindWindow finds.
    CreateWindowExW(0, windowClass.lpszClassName, L"", WS_OVERLAPPED, 0, 0, 10, 10, nullptr, nullptr, instance, nullptr);
    if (mode == "late") Sleep(2000);
    if (mode != "hang" && healthToken(token)) {
        if (const HANDLE healthy = OpenEventW(EVENT_MODIFY_STATE, FALSE, healthEventName(token).c_str()))
            SetEvent(healthy);
    }
    if (mode == "late") Sleep(2500);
    if (mode == "deaf") Sleep(20000);
    // Ends by itself if a test is stopped, so that no copy is left running.
    SetTimer(nullptr, 0, 60000, [](HWND, UINT, UINT_PTR, DWORD) { PostQuitMessage(0); });
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
    return 0;
}
