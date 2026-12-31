#include "graphics/icon_cache.h"
#include "app/dock/dock_images.h"
#include <deque>
#include <vector>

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
        struct Item {std::wstring exe;};
        std::vector<Item> items;
        for(int i=0;i<14;++i)items.push_back({std::to_wstring(i)});
        dx::DockPictures<int> dock;
        std::deque<std::wstring> pending;
        std::unordered_map<std::wstring,std::shared_ptr<const int>> images;
        dock.prioritize(pending,items);
        dock.prioritize(pending,items);
        require(pending.size()==14&&!dock.find(L"0"),"cold draw never loads synchronously");
        std::swap(items[0],items[13]);
        items[2].exe=L"replacement";
        for(int i=0;i<14;++i)images.emplace(std::to_wstring(i),std::make_shared<int>(i));
        int painted=0;
        dock.sync(items,images,[&](size_t slot){
            ++painted;
            require(slot!=2&&*dock.find(items[slot].exe)==std::stoi(items[slot].exe),"late icon matched by path");
        });
        require(painted==13&&!dock.find(L"2"),"obsolete icon ignored after reorder");
        pending.clear();
        dock.prioritize(pending,items);
        require(pending.size()==1&&pending.front()==L"replacement","grid changes preserve outstanding Dock requests");
        images.clear();
        dock.sync(items,images,[&](size_t){++painted;});
        require(painted==13&&*dock.find(L"0")==0,"cached redraw survives grid eviction");
        dock.clear();
        require(!dock.find(L"0"),"release on shutdown");
    }
    {
        // A pin rewritten in another case keeps its slot, so the Dock is not rebuilt and asks for nothing.
        struct Item {std::wstring exe;};
        std::vector<Item> items{{L"C:\\Apps\\Shown.exe"},{L"C:\\Apps\\Loading.exe"}};
        dx::DockPictures<int> dock;
        std::deque<std::wstring> pending;
        std::unordered_map<std::wstring,std::shared_ptr<const int>> images;
        images.emplace(items[0].exe,std::make_shared<int>(1));
        dock.sync(items,images,[](size_t){});
        dock.prioritize(pending,items);
        require(pending.size()==1&&pending.front()==items[1].exe,"one icon is shown and one is loading");
        const auto asked=pending.front();
        items={{L"c:\\apps\\SHOWN.EXE"},{L"c:\\apps\\LOADING.EXE"}};
        require(dock.find(items[0].exe)&&*dock.find(items[0].exe)==1,"a shown icon stays after a case change");
        dock.prioritize(pending,items);
        require(pending.size()==1&&pending.front()==items[1].exe,"the same file is not queued twice");
        images.emplace(asked,std::make_shared<int>(2)); // Loaded under the path first asked for.
        std::vector<size_t> painted;
        dock.sync(items,images,[&](size_t slot){painted.push_back(slot);});
        require(painted==std::vector<size_t>{1},"the late icon repaints its slot only");
        require(dock.find(items[1].exe)&&*dock.find(items[1].exe)==2,"an icon loading during a case change arrives");
        require(dock.find(items[0].exe)&&*dock.find(items[0].exe)==1,"and the shown one is kept");
    }
    {
        struct TestImage { std::unique_ptr<int> pixels; };
        struct Item { std::wstring exe; };
        const auto makeImg = [](int value) {
            return std::make_shared<const TestImage>(TestImage{std::make_unique<int>(value)});
        };
        const auto blank = std::make_shared<const TestImage>();

        dx::DockPictures<TestImage> dock;
        std::vector<Item> items{{L"C:\\Apps\\Sample\\app-1.0.0\\Sample.exe"}};
        std::deque<std::wstring> pending;
        std::unordered_map<std::wstring, std::shared_ptr<const TestImage>> images;

        // A blank image must never be cached or block future retries.
        images.emplace(items[0].exe, blank);
        int painted = 0;
        dock.sync(items, images, [&](size_t) { ++painted; });
        require(!painted && !dock.find(items[0].exe) && dock.needsLoad(items[0].exe),
            "a blank image is not stored and keeps needsLoad true");
        dock.prioritize(pending, items);
        require(pending.size() == 1 && pending.front() == items[0].exe,
            "a slot with only a blank image is queued again");

        // A valid image arrives, replaces the missing slot, and clears needsLoad.
        const auto v1 = makeImg(10);
        images[items[0].exe] = v1;
        dock.sync(items, images, [&](size_t slot) { require(slot == 0, "valid image repaints slot 0"); ++painted; });
        require(painted == 1 && dock.find(items[0].exe) && *dock.find(items[0].exe)->pixels == 10 &&
            !dock.needsLoad(items[0].exe), "valid image is shown and clears needsLoad");

        // markRefresh retains the existing valid image, ignores blank reloads, and swaps on a new valid image.
        dock.markRefresh(items[0].exe);
        require(dock.find(items[0].exe) && *dock.find(items[0].exe)->pixels == 10 && dock.needsLoad(items[0].exe),
            "markRefresh keeps the displayed icon while requesting reload");
        pending.clear();
        dock.prioritize(pending, items);
        require(pending.size() == 1 && pending.front() == items[0].exe,
            "markRefresh prioritizes the slot for reloading");
        images[items[0].exe] = blank;
        dock.sync(items, images, [&](size_t) { ++painted; });
        require(painted == 1 && dock.find(items[0].exe) && *dock.find(items[0].exe)->pixels == 10 &&
            dock.needsLoad(items[0].exe), "a failed refresh keeps the previous icon");
        images[items[0].exe] = v1;
        dock.sync(items, images, [&](size_t) { ++painted; });
        require(painted == 1 && dock.needsLoad(items[0].exe),
            "the same picture pointer does not satisfy a refresh");
        const auto v2 = makeImg(20);
        images[items[0].exe] = v2;
        dock.sync(items, images, [&](size_t slot) { require(slot == 0, "refreshed image repaints slot 0"); ++painted; });
        require(painted == 2 && dock.find(items[0].exe) && *dock.find(items[0].exe)->pixels == 20 &&
            !dock.needsLoad(items[0].exe), "a new valid image completes refresh");

        // migrate preserves the displayed icon under the new path until the new path's icon arrives.
        const std::wstring newPath = L"C:\\Apps\\Sample\\app-1.0.1\\Sample.exe";
        dock.migrate(items[0].exe, newPath);
        items[0].exe = newPath;
        images.clear();
        dock.sync(items, images, [&](size_t) { ++painted; });
        require(painted == 2 && dock.find(newPath) && *dock.find(newPath)->pixels == 20 &&
            dock.needsLoad(newPath), "migrated icon survives sync until new icon arrives");
        pending.clear();
        dock.prioritize(pending, items);
        require(pending.size() == 1 && pending.front() == newPath,
            "migrated slot queues the new path for loading");
        images.emplace(newPath, makeImg(30));
        dock.sync(items, images, [&](size_t slot) { require(slot == 0, "new version icon repaints slot 0"); ++painted; });
        require(painted == 3 && dock.find(newPath) && *dock.find(newPath)->pixels == 30 &&
            !dock.needsLoad(newPath), "new version icon replaces the migrated image");
    }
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
