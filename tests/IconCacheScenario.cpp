#include "graphics/icon_cache.h"

#include <cstdio>
#include <cstdlib>

using dx::IconCache;

namespace {
void require(bool value, const char* message) {
    if (value) return;
    std::fprintf(stderr, "icon cache: %s\n", message);
    std::exit(1);
}
int loads = 0;
HICON icon(const std::wstring& path) {
    ++loads;
    return path == L"missing" ? nullptr : CopyIcon(LoadIconW(nullptr, IDI_APPLICATION));
}
}

int main() {
    {
        IconCache cache(3);
        const HICON first = cache.get(L"a", icon);
        require(first && cache.get(L"a", icon) == first && loads == 1, "a cached path is loaded once");
        require(cache.get(L"b", icon) && cache.get(L"c", icon) && cache.size() == 3, "up to the limit");
        require(cache.get(L"d", icon) && cache.size() == 1, "a later path still gets an icon");
        require(cache.get(L"a", icon) && loads == 5, "a discarded path is loaded again");
        require(!cache.get(L"", icon) && loads == 5, "an empty path is not loaded");
        require(!cache.get(L"missing", icon) && !cache.get(L"missing", icon) && loads == 6, "a failure is remembered");
    }
    const auto before = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    {
        IconCache cache(8);
        for (int i = 0; i < 1000; ++i) require(cache.get(std::to_wstring(i), icon) != nullptr, "many paths");
        require(cache.size() <= 8, "the cache stays bounded");
    }
    require(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) < before + 16, "discarded icons are destroyed");
    return 0;
}
