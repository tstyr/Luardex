// The names shown for the apps behind media sessions, against the Start menu of the PC that runs the test.
#include "services/app_catalog.h"

#include <cstdio>

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAILED: %s\n", what); ++failures; }
}
}

int main() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    check(dx::appName(L"").empty(), "no ID gives no name");
    check(dx::appName(L"LuardexNoSuchPlayer.exe") == L"LuardexNoSuchPlayer", "an unlisted player loses .exe");
    check(dx::appName(L"C:\\No such folder\\LuardexNoSuchPlayer.EXE") == L"LuardexNoSuchPlayer", "and its path");
    check(dx::appName(L"LuardexNoSuchPlayer!App") == L"LuardexNoSuchPlayer!App", "any other unlisted ID is kept");

    constexpr std::wstring_view folder = L"shell:AppsFolder\\";
    int compared = 0;
    for (const auto& app : dx::installedApps()) {
        if (!app.target.starts_with(folder)) continue;
        check(dx::appName(app.target.substr(folder.size())) == app.name, "a listed app has its Start menu name");
        if (++compared == 20) break;
    }
    std::printf("compared %d installed apps\n", compared);
    CoUninitialize();
    return failures ? 1 : 0;
}
