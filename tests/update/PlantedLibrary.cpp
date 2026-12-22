// Stands in for a system library, beside a copy of the installer: it leaves a mark when a program loads it and
// hands every call on, so that the program runs on as it would for its user.
#include <windows.h>
#pragma comment(linker, "/export:BCryptCreateHash=C:\\Windows\\System32\\bcrypt.BCryptCreateHash")
#pragma comment(linker, "/export:BCryptDestroyHash=C:\\Windows\\System32\\bcrypt.BCryptDestroyHash")
#pragma comment(linker, "/export:BCryptFinishHash=C:\\Windows\\System32\\bcrypt.BCryptFinishHash")
#pragma comment(linker, "/export:BCryptGenRandom=C:\\Windows\\System32\\bcrypt.BCryptGenRandom")
#pragma comment(linker, "/export:BCryptHashData=C:\\Windows\\System32\\bcrypt.BCryptHashData")

BOOL WINAPI DllMain(HINSTANCE library, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    wchar_t path[1024]{};
    if (!GetModuleFileNameW(library, path, 1000)) return TRUE;
    wcscat_s(path, L".loaded");
    CloseHandle(CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
    return TRUE;
}
