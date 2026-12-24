#pragma once
#include "core/common.h"

namespace dx {
// Explorer and Notepad. Used for first run, reset and files without a pins key; a saved [] stays empty.
std::vector<std::wstring> defaultPins();
// Keep the old ID reserved so saved module orders retain all other IDs.
inline constexpr int retiredWallpaperModule=8;
// One widget of a plugin that the user put on the desktop (docs/plugins.md). Kept while the plugin is off.
struct PluginWidgetPlacement {
    std::wstring plugin, widget;
    std::wstring monitor;             // Device path of the display it is on; empty is the primary one.
    int x{}, y{}, width{}, height{};  // DIP, from the top left of that display's work area.
    bool visible{true};
    std::wstring settings;            // This widget's own values, as a JSON object; empty is the defaults.
    bool operator==(const PluginWidgetPlacement&) const=default;
};
inline constexpr size_t pluginPlacementLimit=8; // The widgets the plugin manager can show at once.

struct Config {
    bool notificationAccess{}, persistNotices{}, glass{true}, light{}, wallAccent{}, dockAlways{}, hideTaskbar{true}, saver{}, reserveTop{true};
    bool weatherBar{}, clockWidget{}, statsWidget{}, weatherWidget{}, widgetTransparent{};
    bool systemTheme{};
    // Reserve work area for the expanded Dock and release the hidden taskbar's. Off keeps the Dock overlaid.
    bool dockWorkArea{}, dockIndicator{true};
    int widgetCorner{1}, widgetOpacity{94}, uiScale{100}, corner{26}, spacing{10}, tint{}, surfaceOpacity{97};
    std::wstring face{L"Segoe UI"};
    bool showMetrics{true}, showMedia{true}, showNotifications{true}, reduceMotion{};
    bool remoteMotion{}; // Animate in a Remote Desktop session too, where Windows turns animations off.
    bool showAdditionalClocks{true}, showTrayApps{true};
    std::wstring game, keepPlaying, video, image, city;
    std::vector<std::wstring> pins{defaultPins()}, gallery, favorites, wallpaperHistory;
    bool launcherList{},launcherRecent{true},launcherMotion{true},launcherSmooth{true};
    // The sections of the launcher that can be left out, and the ones folded away (bit = launcher::sectionKinds).
    bool launcherPinned{true},launcherFrequent{true},launcherAll{true};
    int launcherCollapsed{};
    int launcherIcon{40},launcherWidth{850},launcherHeight{665},launcherSpeed{100};
    // Tile spacing (close, standard, open), the order it opens with (launcher::Order) and where (top, centre, bottom).
    int launcherDensity{1},launcherOrder{},launcherPosition{1};
    // How it is shown: 0 covers the screen with pages, 1 is the window. The other launcher keys serve both.
    int launcherStyle{};
    std::vector<std::wstring> launcherFavorites;
    std::vector<int> modules{1, 2, 3, 9, 4, 5, 6, 7};
    std::vector<std::wstring> plugins; // Ids of the plugins the user turned on (docs/plugins.md).
    std::vector<PluginWidgetPlacement> pluginWidgets;
    // Unlocked by a key sequence in the settings window. Read only in the development profile, so that a
    // file exported from it shows nothing in the product.
    bool debugMenu{};
    // problem: set when a settings file exists but could not be used as it is. unread: another program held the
    // file all the time, so this is the backup, and what the file holds is not known.
    static Config load(bool safe,std::wstring_view* problem=nullptr,bool* unread=nullptr);
    // Reads settings.json or its backup from directory; load() logs the reported problem.
    static Config loadFrom(const fs::path& directory, std::wstring_view* problem = nullptr, bool* unread = nullptr);
    // An unread file is set aside instead of being replaced; unread is cleared when that is done.
    bool save(bool& unread) const;
    bool saveTo(const fs::path& directory, bool& unread) const;
    // backup keeps the file being replaced as path + .bak; a file the user exports to gets none.
    bool exportTo(const fs::path& path,bool backup=true) const;
    // userFile: a file picked by the user must contain at least one settings key.
    static bool importFrom(const fs::path& path, Config& config, bool userFile=false);
    // For safe mode, where load() does not read the file. stored() is the file, else its .bak.
    static Config stored(const fs::path& path);
    // exportTo(), but an unreadable file is first set aside as load() does, so that it does not become the .bak.
    bool replaceFile(const fs::path& path) const;
};
}
