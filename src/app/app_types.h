#pragma once
#include "app/tool/settings_layout.h"
#include "graphics/glass.h"
#include "graphics/icon_images.h"
#include "graphics/panel_motion.h"
#include "services/services.h"
#include "services/system_data.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <unordered_map>

namespace dx {
enum class Panel { closed, media, notice, control, monitor, calendar, wallpaper, weather, fresh, tray, plugin };
enum class Tool { settings, search, apps };
enum class ControlPage {overview,output,mixer,network,radio};

struct AsyncFileSearch {
    FileQueryResult result;
    std::wstring pendingQuery;
    unsigned long long completed{};
    bool running{};
};
struct AsyncSurface {
    std::mutex mutex;
    HWND owner{};
    RadioStatus radio;
    AsyncFileSearch exactFiles,substringFiles;
    unsigned long long generation{};
};

struct Index {
    // An image loader may still be in the shell when the main GDI+ session ends.
    // Destroy this lease after every cached image, even on the worker's last reference.
    struct Graphics {
        ULONG_PTR token{};
        ~Graphics(){if(token)Gdiplus::GdiplusShutdown(token);}
    } graphics;
    std::mutex mutex;
    std::condition_variable_any work;
    std::vector<AppItem> apps, menu;
    std::deque<std::wstring> pending, cachedOrder;
    std::unordered_map<std::wstring,std::shared_ptr<const DockImages::Image>> images;
    std::vector<std::wstring> arrived; // Icons loaded since the last gridImagesReady was handled.
    bool ready{}, imagesPosted{};
};
struct DockItem { std::wstring exe,name; std::vector<HWND> windows; };
// One window on the Dock preview. The buttons are kept for the next preview, so `target` is empty when unused.
struct DockPreviewTile {
    HWND open{},close{}; // `open` covers the title and the image and brings the window forward.
    HWND target{};
    HTHUMBNAIL thumbnail{};
};
struct Tooltip {
    HWND window{};
    ui::GlassSurface surface;
    std::array<std::wstring,2> lines;
    bool glass{};
};
struct AdditionalClock {
    std::wstring zoneId,name,time;
    DYNAMIC_TIME_ZONE_INFORMATION zone{};
    bool valid{};
};
struct BarItem { HWND button{}; int pos{},size{}; };
using ui::SettingsColumns;
struct SettingsRow {
    std::vector<HWND> controls;
    int height{};
    SettingsColumns columns{};
    bool grouped{};
};
struct SettingsPane {
    HWND window{};
    int scroll{}, extent{}, dragOffset{-1};
    bool scrollHover{};
    ui::SettingsScrollMotion motion;
    std::vector<RECT> sections, rules;
};
using DropdownPose=ui::PanelPose;
struct DropdownMotion {
    DropdownPose from,to;
    int duration{},updates{};
    long long started{},last{};
    double maxInterval{};
};
} // namespace dx
