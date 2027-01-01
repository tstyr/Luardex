#pragma once
#include "core/common.h"
#include "services/display_topology.h"
#include "services/layout_profile.h"
#include "services/own_scene.h"
#include "services/widget_placement.h"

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
    std::wstring style{};             // The look that was picked of those it offers; empty is the first.
    std::wstring stackId{};           // As those of a built-in one (WidgetPlacement).
    int stackOrder{};
    bool stackActive{true};
    bool operator==(const PluginWidgetPlacement&) const=default;
};
inline constexpr size_t quietNoticeLimit=32; // Apps in Config::quietNotices.
inline constexpr size_t pluginPlacementLimit=8; // The widgets the plugin manager can show at once.
inline constexpr size_t pluginStopLimit=512; // Entries of Config::pluginStops.

// The ranges of the look, for a value that a file gives: settings.json and a theme pack alike.
namespace lookLimits {
inline constexpr int scaleLeast=80, scaleMost=130, cornerLeast=16, cornerMost=32, spacingLeast=6, spacingMost=16,
    tintMost=3, opacityLeast=75, widgetOpacityLeast=35;
inline constexpr size_t faceMost=31; // LF_FACESIZE without the end.
}

struct Config {
    bool notificationAccess{}, persistNotices{}, glass{true}, light{}, wallAccent{}, dockAlways{}, hideTaskbar{true}, saver{}, reserveTop{true};
    bool weatherBar{};
    // While something plays, the accent follows the colour of its album art. Not with a high-contrast scheme.
    bool ambientMedia{true};
    std::vector<WidgetPlacement> widgets{standardWidgets()}; // The built-in ones; at least one of each kind.
    WidgetPlacement& widget(BuiltInWidget kind) { return firstWidget(widgets,kind); }
    // Whether any of the kind is on, so that what it shows has to be kept up to date.
    bool shows(BuiltInWidget kind) const {
        return std::any_of(widgets.begin(),widgets.end(),[&](const auto& each){return each.shown&&each.kind==kind;});
    }
    bool systemTheme{};
    bool englishInterface{};
    // Reserve work area for the expanded Dock and release the hidden taskbar's. Off keeps the Dock overlaid.
    bool dockWorkArea{}, dockIndicator{true};
    int widgetOpacity{94}; // Of the widgets of plugins.
    int uiScale{100}, corner{26}, spacing{10}, tint{}, surfaceOpacity{97};
    std::wstring face{L"Segoe UI"};
    std::wstring shellDisplay; // Device interface path, empty for the primary display.
    // Puts the bar, the Dock and the widgets back where they were with the same displays connected.
    bool autoTopologyRestore{true};
    std::vector<TopologyProfile> topologyProfiles; // The last used one first.
    bool showMetrics{true}, showMedia{true}, showNotifications{true}, reduceMotion{};
    // The arrival of a notification: without its text, and not at all for these apps (quietEntry()). Only for what
    // Luardex itself shows; Windows has settings of its own for its banners.
    bool hideNoticeText{};
    std::vector<std::wstring> quietNotices;
    bool remoteMotion{}; // Animate in a Remote Desktop session too, where Windows turns animations off.
    bool showAdditionalClocks{true}, showTrayApps{true};
    bool widgetSaver{true}; // Draw the widgets of plugins less often while Windows saves battery.
    bool widgetPause{true}; // Do not draw the widgets of plugins that a maximized or full-screen window hides.
    bool welcomeBack{true}; // A card says what came while Windows was locked.
    bool widgetKey{true}; // Ctrl+Alt+W brings the widgets in front of the other windows.
    int layoutMode{};
    // The app in front, a presentation and the battery choose the layout, and layoutMode is what is left without
    // them. Off: layoutMode is locked.
    bool autoScene{true};
    std::vector<OwnScene> ownScenes; // Desks that the user saved, at most ownSceneMost.
    std::array<std::wstring,3> layoutApps; // Exact executable names, work, game, and simple respectively.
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
    // Information the user stopped handing to a plugin, each "plugin id/permission". Kept while the plugin is off,
    // removed or replaced, and through an import or a reset, so that delivery never comes back on its own.
    std::vector<std::wstring> pluginStops;
    // Unlocked by a key sequence in the settings window. Read only in the development profile, so that a
    // file exported from it shows nothing in the product.
    bool debugMenu{};
    // Not saved: the settings for which the file had a value of another kind, in whole or inside a list. They
    // keep their default, or the rest of the list.
    std::vector<std::wstring> ignored;
    void logIgnored() const; // The names only.
    // Files that are still there although not everything in them is in this Config: another program held them all
    // the time, or the damaged file could not be set aside. They may hold settings that are nowhere else.
    struct Unread {
        bool settings{},backup{};
        bool newer{}; // From a later version, which can still use them: only an import or a reset takes their place.
        explicit operator bool() const { return settings||backup||newer; }
    };
    // problem: set when a settings file exists but could not be used as it is.
    static Config load(bool safe,std::wstring_view* problem=nullptr,Unread* unread=nullptr);
    // Reads settings.json or its backup from directory; load() logs the reported problem.
    static Config loadFrom(const fs::path& directory, std::wstring_view* problem = nullptr, Unread* unread = nullptr);
    // An unread file is set aside instead of being replaced; unread is cleared when that is done. Nothing is written
    // over settings of a newer version.
    bool save(Unread& unread) const;
    bool saveTo(const fs::path& directory, Unread& unread) const;
    // backup keeps the file being replaced as path + .bak; a file the user exports to gets none.
    bool exportTo(const fs::path& path,bool backup=true) const;
    // userFile: a file picked by the user must contain at least one setting that can be used.
    static bool importFrom(const fs::path& path, Config& config, bool userFile=false);
    bool exportLayout(const fs::path& path) const;
    static std::optional<int> importLayout(const fs::path& path);
    // For safe mode, where load() does not read the file. stored() is the file, else its .bak.
    static Config stored(const fs::path& path);
    // exportTo(), but an unreadable file is first set aside as load() does, so that it does not become the .bak.
    bool replaceFile(const fs::path& path) const;
};
}
