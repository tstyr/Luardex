#include "services/config.h"
#include "core/storage.h"
#include "services/config_effects.h"
#include "core/data_profile.h"
#include "services/history.h"
#include "services/launcher_usage.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <semaphore>
#include <thread>
#include <utility>
#include <tuple>
#include <winrt/base.h>

// The import slot atomicWrite calls through, swapped to reproduce a partial ReplaceFileW failure.
extern "C" void* __imp_ReplaceFileW;
extern "C" void* __imp_GetTickCount64;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void writeFixture(const dx::fs::path& path, std::string_view json) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(json.data(), static_cast<std::streamsize>(json.size()));
    stream.close();
    require(static_cast<bool>(stream), "could not write test fixture");
}

void checkTopologies(const dx::fs::path& fixture, const dx::fs::path& exported);

void checkWidgets(const dx::fs::path& fixture, const dx::fs::path& exported) {
    using Kind = dx::BuiltInWidget;
    const auto looks = [](dx::Config& c, Kind kind, bool shown, bool clear, int corner, int opacity) {
        const auto& one = c.widget(kind);
        return one.shown == shown && one.transparent() == clear && one.corner == corner && one.opacity == opacity && one.automatic;
    };
    const auto read = [&](std::string_view json) {
        dx::Config c;
        writeFixture(fixture, json);
        require(dx::Config::importFrom(fixture, c), "could not read the widgets");
        return c;
    };
    const auto again = [&](const dx::Config& from) {
        dx::Config c;
        require(from.exportTo(exported) && dx::Config::importFrom(exported, c), "could not save and read the widgets");
        return c;
    };
    dx::Config fresh;
    require(fresh.widgets.size() == 4 && fresh.widget(Kind::weather).id == L"weather-1" &&
        fresh.widget(Kind::media).id == L"media-1" &&
        looks(fresh, Kind::clock, false, false, 1, 94) && looks(fresh, Kind::stats, false, false, 1, 94) &&
        looks(fresh, Kind::media, false, false, 1, 94), "the first widgets");

    // One place, background and opacity served all before; each starts from it.
    auto c = read(R"({"clockWidget":true,"widgetTransparent":true,"widgetCorner":2,"widgetOpacity":60})");
    require(c.widgets.size() == 4 && looks(c, Kind::clock, true, true, 2, 60) && looks(c, Kind::weather, false, true, 2, 60) &&
        looks(c, Kind::stats, false, true, 2, 60) && looks(c, Kind::media, false, true, 2, 60) &&
        c.widgetOpacity == 60, "the look all widgets shared was lost");
    // Then each had keys of its own.
    c = read(R"({"weatherWidget":true,"widgetCorner":3,"weatherWidgetCorner":9,"weatherWidgetOpacity":1,"statsWidgetCorner":"0"})");
    require(looks(c, Kind::clock, false, false, 3, 94) && looks(c, Kind::weather, true, false, 3, 35) &&
        looks(c, Kind::stats, false, false, 3, 94) && c.ignored == std::vector<std::wstring>{L"statsWidgetCorner"},
        "limits of the widgets' own keys");

    // The list keeps everything, also what this version cannot draw.
    auto& clock = c.widget(Kind::clock);
    clock.shown = true;
    clock.style = L"outline";
    clock.size = L"huge";
    c.widget(Kind::stats).resize(dx::WidgetSize::large);
    clock.automatic = false;
    clock.monitor = L"display-2";
    clock.x = 40;
    clock.y = -8;
    c.widget(Kind::weather).stand(0);
    c.widget(Kind::weather).clear(true);
    c.widget(Kind::stats).dress(dx::WidgetLook::accent);
    c.widget(Kind::media).dress(dx::WidgetLook::light);
    c.widget(Kind::media).mediaCover = true;
    dx::WidgetPlacement second;
    second.id = dx::newWidgetId(c.widgets, Kind::clock);
    second.kind = Kind::clock;
    second.shown = true;
    second.opacity = 50;
    c.widgets.push_back(second);
    require(second.id == L"clock-2" && again(c).widgets == c.widgets && !c.widget(Kind::clock).transparent() &&
        c.widget(Kind::clock).sized() == dx::WidgetSize::standard && c.widget(Kind::stats).sized() == dx::WidgetSize::large &&
        c.widget(Kind::stats).look() == dx::WidgetLook::accent && c.widget(Kind::clock).look() == dx::WidgetLook::card &&
        c.widget(Kind::media).look() == dx::WidgetLook::light && c.widget(Kind::media).mediaCover &&
        c.widget(Kind::weather).size == L"standard",
        "the widgets changed when they were saved");
    // Widgets on top of each other, of both kinds. The others say nothing about it, as before.
    dx::Config stacked = c;
    const auto text = [&] {
        std::ifstream file(exported, std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(file), {}};
    };
    stacked.pluginWidgets.push_back({L"p", L"w", L"", 1, 2, 240, 120, true, {}});
    require(again(stacked).pluginWidgets == stacked.pluginWidgets && text().find("stack") == std::string::npos &&
        text().find("mediaLeftAlign") == std::string::npos && text().find("mediaShowAlbum") == std::string::npos,
        "a widget on its own tells of a stack or default media flags");
    dx::Config mediaOpts = c;
    mediaOpts.widget(Kind::media).mediaLeftAlign = true;
    mediaOpts.widget(Kind::media).mediaShowAlbum = true;
    auto mediaRead = again(mediaOpts);
    require(mediaRead.widget(Kind::media).mediaLeftAlign && mediaRead.widget(Kind::media).mediaShowAlbum &&
        mediaRead.widget(Kind::media).mediaCover &&
        text().find("mediaLeftAlign") != std::string::npos && text().find("mediaShowAlbum") != std::string::npos &&
        text().find("mediaCover") != std::string::npos,
        "media display flags changed when saved");
    // Legacy media style="cover" migrates cleanly into independent mediaCover=true.
    auto migrated = read(R"({"widgets":[{"kind":"media","style":"cover","shown":true}]})");
    require(migrated.widget(Kind::media).mediaCover && migrated.widget(Kind::media).look() == dx::WidgetLook::card,
        "legacy media cover style did not migrate");
    auto& front = stacked.widget(Kind::stats);
    front.stackId = stacked.widget(Kind::weather).stackId = stacked.pluginWidgets[0].stackId = L"stack-1";
    front.stackOrder = 1;
    stacked.widget(Kind::weather).stackActive = stacked.pluginWidgets[0].stackActive = false;
    stacked.pluginWidgets[0].stackOrder = 2;
    require(again(stacked).widgets == stacked.widgets && again(stacked).pluginWidgets == stacked.pluginWidgets,
        "a stack changed when it was saved");
    front.stand(2);
    require(front.automatic && front.corner == 2 && front.stackId.empty() && !front.stackOrder, "a corner is for one on its own");
    dx::showWidgets(stacked.widgets, Kind::weather, false);
    require(stacked.widget(Kind::weather).stackId.empty() && stacked.widget(Kind::weather).stackActive, "one that is off stayed in its stack");
    const auto odd = read(R"({"widgets":[{"kind":"clock","stackId":7,"stackOrder":3,"stackActive":false},
        {"kind":"stats","stackId":"s","stackOrder":1e9,"stackActive":"no"},{"kind":"weather","stackId":"s","stackOrder":-4}],
        "pluginWidgets":[{"plugin":"p","widget":"w","stackId":"s","stackOrder":null,"stackActive":false}]})");
    require(odd.ignored.empty() && odd.widgets[0].stackId.empty() && odd.widgets[0].stackActive && !odd.widgets[0].stackOrder &&
        odd.widgets[1].stackId == L"s" && odd.widgets[1].stackOrder == dx::widgetStackOrderMost && odd.widgets[1].stackActive &&
        !odd.widgets[2].stackOrder && odd.pluginWidgets[0].stackId == L"s" && !odd.pluginWidgets[0].stackActive, "a stack with mistakes");

    // Taking one off, and the switch that is for all of a kind.
    auto taken = c.widgets;
    dx::takeOffWidget(taken, L"clock-1");
    require(taken.size() == 4 && dx::firstWidget(taken, Kind::clock).id == L"clock-2", "one of two was not removed");
    dx::takeOffWidget(taken, L"clock-2");
    dx::takeOffWidget(taken, L"clock-9");
    require(taken.size() == 4 && !dx::firstWidget(taken, Kind::clock).shown && dx::firstWidget(taken, Kind::clock).opacity == 50,
        "the last of a kind did not keep how it looked");
    dx::Config both = c;
    dx::showWidgets(both.widgets, Kind::clock, false);
    require(!both.shows(Kind::clock) && both.widgets.size() == 5, "a clock stayed on");
    dx::showWidgets(both.widgets, Kind::clock, true);
    require(both.widgets.front().shown && both.widgets.back().shown && !both.shows(Kind::stats), "not every clock came back");
    // A version without the list reads its keys and saves no list: the first of each kind comes back, in its corner.
    std::ifstream stream(exported, std::ios::binary);
    std::string saved{std::istreambuf_iterator<char>(stream), {}};
    stream.close();
    const auto list = saved.find("\"widgets\":");
    require(list != std::string::npos, "no list was saved");
    saved.replace(list, 10, "\"another\":");
    c = read(saved);
    require(c.widgets.size() == 4 && looks(c, Kind::clock, true, false, 3, 94) && looks(c, Kind::weather, true, true, 0, 35),
        "going back to an earlier version and forth lost the widgets");

    // What is wrong in the list costs only that; a kind that is missing comes from the keys.
    c = read(R"({"statsWidget":true,"mediaWidget":true,"widgets":[{"id":"a","kind":"clock","shown":true,"opacity":900,"corner":"x"},7,
        {"id":"a","kind":"clock"},{"id":"b","kind":"moon","shown":true},{"kind":"weather","automatic":false,"x":99999}]})");
    require(c.ignored == std::vector<std::wstring>{L"widgets"} && c.widgets.size() == 5 && c.widgets[0].id == L"a" &&
        looks(c, Kind::clock, true, false, 1, 100) && c.widgets[1].id == L"clock-1" && !c.widgets[1].shown &&
        c.widgets[2].id == L"weather-1" && !c.widgets[2].automatic && c.widgets[2].x == 32000 &&
        looks(c, Kind::stats, true, false, 1, 94) && looks(c, Kind::media, true, false, 1, 94), "a list with mistakes");
    c = read(R"({"clockWidget":true,"widgets":"none"})");
    require(c.ignored == std::vector<std::wstring>{L"widgets"} && looks(c, Kind::clock, true, false, 1, 94), "a list of another type");
    std::string many = R"({"widgets":[)";
    for (int i = 0; i < 20; ++i) many += (i ? "," : "") + std::string(R"({"kind":"clock"})");
    c = read(many + "]}");
    require(c.widgets.size() == dx::builtInPlacementLimit + 3, "the number of widgets has no limit");
}

void checkConfig(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto fixture = directory / "input.json";
    const auto exported = directory / "exported.json";
    writeFixture(fixture, R"({"light":true,"uiScale":600,"surfaceOpacity":20,"modules":[3,3,8,1,2.5,0,10]})");

    dx::Config legacy;
    require(dx::Config::importFrom(fixture, legacy), "could not read legacy settings without schemaVersion");
    require(legacy.light && !legacy.systemTheme, "legacy light mode or its compatibility default changed");
    require(legacy.uiScale == 130 && legacy.surfaceOpacity == 75, "settings limits changed");
    require(legacy.modules == std::vector<int>{3, 1}, "module order, filtering or deduplication changed");
    require(legacy.showTrayApps, "previous settings should get the notification area indicator");
    require(!legacy.dockWorkArea, "previous settings must keep the Dock overlaid");
    require(legacy.dockIndicator, "previous settings should show the Dock indicator");
    require(legacy.widgetSaver, "previous settings should save battery on the widgets of plugins");
    require(legacy.widgetPause, "previous settings should leave hidden widgets undrawn");
    require(legacy.welcomeBack, "previous settings should sum up an absence");
    require(legacy.widgetKey, "previous settings should have the key for the widgets");
    require(legacy.plugins.empty(), "previous settings must not run any plugin");
    require(legacy.pluginStops.empty(), "previous settings stop nothing that a plugin declares");
    require(!legacy.debugMenu, "previous settings must keep the debug menu locked");
    require(!legacy.hideNoticeText && legacy.quietNotices.empty(), "previous settings must show every arrival with its text");
    require(!legacy.remoteMotion, "previous settings must stay still over Remote Desktop");
    require(legacy.ambientMedia, "previous settings should let the accent follow the album art");
    require(legacy.wallpaperHistory.empty(), "a history of wallpapers came from nowhere");
    require(!legacy.launcherList && legacy.launcherRecent && legacy.launcherMotion && legacy.launcherSmooth &&
        legacy.launcherIcon == 40 && legacy.launcherWidth == 850 && legacy.launcherHeight == 665 &&
        legacy.launcherSpeed == 100 && legacy.launcherFavorites.empty() && legacy.launcherPinned && legacy.launcherFrequent &&
        legacy.launcherAll && !legacy.launcherCollapsed && legacy.launcherDensity == 1 && !legacy.launcherOrder &&
        legacy.launcherPosition == 1 && legacy.launcherStyle == 0,
        "previous settings must receive the launcher defaults");
    legacy.launcherList = true;
    legacy.launcherRecent = legacy.launcherMotion = legacy.launcherSmooth = false;
    legacy.launcherPinned = legacy.launcherFrequent = legacy.launcherAll = false;
    legacy.launcherCollapsed = 9;
    legacy.launcherIcon = 48;
    legacy.launcherWidth = 990;
    legacy.launcherHeight = 580;
    legacy.launcherSpeed = 125;
    legacy.launcherDensity = 2;
    legacy.launcherOrder = 3;
    legacy.launcherPosition = 0;
    legacy.launcherStyle = 1;
    legacy.remoteMotion = true;
    legacy.ambientMedia = false;
    legacy.hideNoticeText = true;
    legacy.quietNotices = {L"test.app\nテスト", L"\nID なし"};
    legacy.launcherFavorites = {L"test-launcher:second", L"test-launcher:first"};
    legacy.plugins = {L"test.plugin.one"};
    legacy.pluginStops = {L"test.plugin.one/events:media", L"test.plugin.gone/launcher:query"};
    legacy.debugMenu = true;
    legacy.pluginWidgets = {{L"test.plugin.one", L"clock", L"\\\\?\\DISPLAY#test", -40, 12, 240, 120, false,
        L"{\"label\":\"mine\"}", L"bold"}, {L"test.plugin.one", L"other", L"", 16, 16, 200, 64, true, L""}};
    legacy.showTrayApps = false;
    legacy.dockWorkArea = true;
    legacy.dockIndicator = false;
    legacy.widgetSaver = false;
    legacy.widgetPause = false;
    legacy.widgetKey = false;
    legacy.welcomeBack = false;
    legacy.city = L"テスト";
    require(legacy.exportTo(exported), "could not export settings");

    dx::Config roundTrip;
    require(dx::Config::importFrom(exported, roundTrip), "could not reimport exported settings");
    require(roundTrip.light && roundTrip.uiScale == legacy.uiScale &&
        roundTrip.surfaceOpacity == legacy.surfaceOpacity && roundTrip.modules == legacy.modules &&
        roundTrip.city == legacy.city && !roundTrip.showTrayApps && roundTrip.dockWorkArea && !roundTrip.dockIndicator &&
        roundTrip.plugins == legacy.plugins && roundTrip.debugMenu,
        "settings changed during export and import");
    require(roundTrip.launcherList && !roundTrip.launcherRecent && !roundTrip.launcherMotion &&
        !roundTrip.launcherSmooth && roundTrip.launcherIcon == legacy.launcherIcon &&
        roundTrip.launcherWidth == legacy.launcherWidth && roundTrip.launcherHeight == legacy.launcherHeight &&
        roundTrip.launcherSpeed == legacy.launcherSpeed && roundTrip.launcherFavorites == legacy.launcherFavorites,
        "launcher preferences or favorite order changed during export and import");
    require(!roundTrip.launcherPinned && !roundTrip.launcherFrequent && !roundTrip.launcherAll && roundTrip.launcherCollapsed == 9,
        "launcher sections changed during export and import");
    require(roundTrip.launcherDensity == 2 && roundTrip.launcherOrder == 3 && roundTrip.launcherPosition == 0,
        "launcher spacing, order or position changed during export and import");
    require(roundTrip.launcherStyle == 1, "the launcher's window style changed during export and import");
    require(roundTrip.hideNoticeText && roundTrip.quietNotices == legacy.quietNotices, "the arrival settings changed during export and import");
    require(roundTrip.remoteMotion, "motion over Remote Desktop changed during export and import");
    require(!roundTrip.ambientMedia, "following the album art changed during export and import");
    writeFixture(fixture, R"({"ambientMedia":"no","corner":28})");
    dx::Config oddAmbient;
    require(dx::Config::importFrom(fixture, oddAmbient) && oddAmbient.ambientMedia && oddAmbient.corner == 28 &&
        oddAmbient.ignored == std::vector<std::wstring>{L"ambientMedia"}, "a value of another kind leaves the album art setting at its default");
    require(!roundTrip.widgetSaver, "saving battery on widgets changed during export and import");
    require(!roundTrip.widgetPause, "pausing hidden widgets changed during export and import");
    require(!roundTrip.welcomeBack, "the card after an absence changed during export and import");
    require(!roundTrip.widgetKey, "the key for the widgets changed during export and import");
    require(roundTrip.pluginStops == legacy.pluginStops, "stopped permissions changed during export and import");
    writeFixture(fixture, R"({"launcherDensity":9,"launcherOrder":-4,"launcherPosition":7,"launcherStyle":5})");
    dx::Config wild;
    require(dx::Config::importFrom(fixture, wild) && wild.launcherDensity == 2 && !wild.launcherOrder &&
        wild.launcherPosition == 2 && wild.launcherStyle == 1, "launcher settings outside their range must be limited");
    writeFixture(fixture, R"({"launcherStyle":-3})");
    dx::Config below;
    below.launcherStyle = 1;
    require(dx::Config::importFrom(fixture, below) && below.launcherStyle == 0,
        "a launcher style below its range must become the full screen");

    checkWidgets(fixture, exported);
    checkTopologies(fixture, exported);

    require(roundTrip.pluginWidgets == legacy.pluginWidgets, "placed widgets changed during export and import");
    // The used and the added wallpapers were one list before.
    writeFixture(fixture, R"({"gallery":["C:\\a.png","C:\\b.png","c:\\A.PNG"]})");
    dx::Config walls;
    require(dx::Config::importFrom(fixture, walls) && walls.gallery == std::vector<std::wstring>{L"C:\\a.png", L"C:\\b.png"} &&
        walls.wallpaperHistory == walls.gallery, "the wallpapers of previous settings were lost or repeated");
    walls.wallpaperHistory = {L"C:\\b.png"};
    require(walls.exportTo(exported) && dx::Config::importFrom(exported, walls) && walls.gallery.size() == 2 &&
        walls.wallpaperHistory == std::vector<std::wstring>{L"C:\\b.png"}, "the history of wallpapers changed during export and import");
    walls.wallpaperHistory.clear();
    require(walls.exportTo(exported) && dx::Config::importFrom(exported, walls) && walls.wallpaperHistory.empty(),
        "an emptied history of wallpapers came back");

    // Entries that cannot be used are left out; the rest of the file is read.
    writeFixture(fixture, R"({"light":true,"pluginWidgets":[1,{"widget":"a"},{"plugin":"p.q","widget":"a",
        "width":9000,"height":1,"x":"0","settings":[1]},{"plugin":"p.q","widget":"b","width":1,"height":900},
        {"plugin":"p.q","widget":"b"}]})");
    dx::Config odd;
    require(dx::Config::importFrom(fixture, odd) && odd.light && odd.pluginWidgets.size() == 2,
        "one unusable placement lost the file or was kept");
    require(odd.ignored == std::vector<std::wstring>{L"pluginWidgets"}, "an unusable placement was not named");
    require(odd.pluginWidgets[0].widget == L"a" && odd.pluginWidgets[0].width == 480 &&
        odd.pluginWidgets[0].height == 48 && odd.pluginWidgets[0].x == 0 && odd.pluginWidgets[0].settings.empty() &&
        odd.pluginWidgets[1].width == 120 && odd.pluginWidgets[1].height == 480, "placement limits");

    // So are settings of another kind: each keeps its default, and none takes the others along.
    writeFixture(fixture, R"({"light":true,"glass":"no","uiScale":"110","corner":null,"city":7,"face":["x"],"gallery":{},
        "pins":["C:\\a.exe",3,null,"C:\\b.exe"],"favorites":null,"modules":[3,"1",1],"hideTaskbar":0,"reserveTop":"true","persistNotices":"yes",
        "launcherWidth":900,"pluginWidgets":"none","enabledPlugins":[1,"test.plugin"],"wallpaperHistory":5})");
    dx::Config mixed;
    const dx::Config standard;
    require(dx::Config::importFrom(fixture, mixed), "one setting of another kind lost the whole file");
    require(mixed.light && mixed.launcherWidth == 900 && mixed.pins == std::vector<std::wstring>{L"C:\\a.exe", L"C:\\b.exe"} &&
        mixed.modules == std::vector<int>{3, 1} && mixed.plugins == std::vector<std::wstring>{L"test.plugin"},
        "the usable settings were not kept");
    require(mixed.glass == standard.glass && mixed.uiScale == standard.uiScale && mixed.corner == standard.corner &&
        mixed.city.empty() && mixed.face == standard.face && mixed.gallery.empty() && mixed.favorites.empty() &&
        !mixed.persistNotices && mixed.pluginWidgets.empty() && mixed.wallpaperHistory.empty(),
        "an unusable setting did not keep its default");
    require(!mixed.hideTaskbar && !mixed.reserveTop, "an unusable setting took the taskbar or a part of the screen");
    const auto named = [&](const wchar_t* key) {
        return std::count(mixed.ignored.begin(), mixed.ignored.end(), key) == 1;
    };
    require(mixed.ignored.size() == 15 && named(L"uiScale") && named(L"hideTaskbar") && named(L"pins") &&
        named(L"modules") && named(L"enabledPlugins"), "the unusable settings were not named");
    require(mixed.exportTo(exported) && dx::Config::importFrom(exported, mixed) && mixed.ignored.empty() && mixed.light,
        "saving did not repair the file");
    writeFixture(fixture, R"({"schemaVersion":"1","light":true})");
    require(!dx::Config::importFrom(fixture, mixed), "an unreadable schema version was accepted");
    // The same names in a file of another program: importing it would reset everything.
    writeFixture(fixture, R"({"image":{"width":1},"modules":{},"light":"off"})");
    require(!dx::Config::importFrom(fixture, mixed, true), "a file without one usable setting was imported");
    writeFixture(fixture, R"({"image":{"width":1},"uiScale":90})");
    require(dx::Config::importFrom(fixture, mixed, true) && mixed.uiScale == 90, "a file with a usable setting was refused");

    // What the user stopped cannot be read: nothing may then be handed out, so the plugins are left off.
    for (const std::string_view stops : {std::string_view(R"("test.plugin.one/events:media")"), std::string_view("{}"),
            std::string_view(R"([1,"test.plugin.one/events:media"])"), std::string_view(R"([""])")}) {
        writeFixture(fixture, std::string(R"({"light":true,"enabledPlugins":["test.plugin.one"],"stoppedPluginPermissions":)") +
            std::string(stops) + "}");
        dx::Config unclear;
        require(dx::Config::importFrom(fixture, unclear) && unclear.light && unclear.plugins.empty(),
            "plugins ran although what was stopped could not be read");
    }
    std::string many = R"({"enabledPlugins":["test.plugin.one"],"stoppedPluginPermissions":["a.b/events:media")";
    for (size_t i = 0; i < dx::pluginStopLimit; ++i) many += R"(,"a.b/events:media")";
    writeFixture(fixture, many + "]}");
    dx::Config crowded;
    require(dx::Config::importFrom(fixture, crowded) && crowded.plugins.empty(),
        "plugins ran although not every stopped permission was kept");
    require(crowded.ignored == std::vector<std::wstring>{L"stoppedPluginPermissions"},
        "too many stopped permissions were not named, so nothing would tell of it");
    writeFixture(fixture, R"({"enabledPlugins":["test.plugin.one"],"stoppedPluginPermissions":[]})");
    dx::Config clear;
    require(dx::Config::importFrom(fixture, clear) && clear.plugins.size() == 1 && clear.ignored.empty(),
        "an empty list of stopped permissions turned a plugin off");

    // The settings before a stop do not come back with it undone when the file is lost or damaged.
    {
        const auto folder = directory / L"stops-kept";
        dx::fs::create_directories(folder);
        const auto file = folder / L"settings.json", spare = folder / L"settings.json.bak";
        dx::Config saved;
        saved.plugins = {L"test.plugin.one"};
        saved.light = false;
        dx::Config::Unread unread;
        require(saved.saveTo(folder, unread), "could not save");
        saved.light = true;
        require(saved.saveTo(folder, unread), "could not save again");
        dx::Config older;
        require(dx::Config::importFrom(spare, older) && !older.light, "the .bak is the settings before this save");
        saved.pluginStops = {L"test.plugin.one/events:media"};
        require(saved.saveTo(folder, unread), "could not save a stop");
        require(dx::Config::importFrom(spare, older) && older.pluginStops == saved.pluginStops,
            "the .bak would give back what was stopped");
        writeFixture(file, "not settings");
        const auto restored = dx::Config::loadFrom(folder);
        require(restored.plugins == saved.plugins && restored.pluginStops == saved.pluginStops,
            "a damaged file undid a stop");
        // Taking a stop away, or saving something else, leaves the settings before it in the .bak as usual.
        saved.light = false;
        require(saved.saveTo(folder, unread) && dx::Config::importFrom(spare, older) && older.light,
            "an ordinary save wrote over the .bak");
        saved.pluginStops.clear();
        require(saved.saveTo(folder, unread) && dx::Config::importFrom(spare, older) && older.pluginStops.size() == 1,
            "the .bak was not left as it was");
        // Only the .bak is left, from an interrupted replace: the next save with a stop mends it.
        dx::fs::remove(file);
        saved.pluginStops = {L"test.plugin.one/events:theme"};
        require(saved.saveTo(folder, unread) && dx::Config::importFrom(spare, older) &&
            older.pluginStops == saved.pluginStops, "a stale .bak was left behind");
    }

    // Neither an import nor a reset gives back what the user stopped, and a change of it is applied.
    {
        dx::Config before, next;
        before.pluginStops = {L"test.plugin.one/events:window"};
        require(dx::configEffects(before, next).plugins && dx::configEffects(next, before).plugins,
            "a change of stopped permissions needs to be applied");
        dx::keepPluginStops(before, next);
        require(next.pluginStops == before.pluginStops && !dx::configEffects(before, next).plugins,
            "a reset gave back what was stopped");
        next.pluginStops = {L"test.plugin.one/events:media"};
        dx::keepPluginChoice(before, next);
        require(next.pluginStops == before.pluginStops, "an import decided what a plugin is given");
    }

    // A file may name plugins, but importing it must not turn them on or off.
    dx::Config current;
    require(dx::configEffects(current, roundTrip).plugins, "a change of plugins needs to be applied");
    dx::keepPluginChoice(current, roundTrip);
    require(roundTrip.plugins.empty() && !dx::configEffects(current, roundTrip).plugins,
        "an imported file turned a plugin on");
    current.plugins = {L"test.plugin.two"};
    current.pluginWidgets = {{L"test.plugin.two", L"mine", L"", 8, 8, 200, 100, true, L""}};
    dx::keepPluginChoice(current, roundTrip);
    require(roundTrip.plugins == current.plugins, "an import changed which plugins run");
    require(roundTrip.pluginWidgets == current.pluginWidgets, "an import changed the widgets on the desktop");
    roundTrip.pluginWidgets = legacy.pluginWidgets;
    roundTrip.plugins = legacy.plugins;

    writeFixture(fixture, R"({"schemaVersion":99,"light":false})");
    require(!dx::Config::importFrom(fixture, roundTrip), "unsupported schema was accepted");
    writeFixture(fixture, "{");
    require(!dx::Config::importFrom(fixture, roundTrip), "invalid JSON was accepted");
    require(roundTrip.light && roundTrip.city == legacy.city, "failed import overwrote the current settings");
}

// In memory only: load, save and eraseFile would reach the real profile.
void checkHistoryRemoval() {
    FILETIME clock{};
    GetSystemTimeAsFileTime(&clock);
    const auto now = static_cast<long long>((static_cast<ULONGLONG>(clock.dwHighDateTime) << 32) | clock.dwLowDateTime);

    dx::NoticeHistory history;
    std::vector<dx::NoticeKey> removed;
    for (unsigned id = 1; id <= 500; ++id) {
        history.entries.push_back({id, now, L"app", L"title", L"", L""});
        if (id > 1) removed.emplace_back(id, now);
    }
    removed.emplace_back(2u, now);
    history.remove(removed);
    require(history.entries.size() == 1 && history.entries.front().id == 1, "batch removal kept or lost the wrong entries");
    require(history.ignored.size() == 499, "removed notices must be ignored exactly once");
    require(!history.accept({2, now, L"app", L"title", L"", L""}), "a removed notice was accepted again");
    require(history.accept({2, now + 1, L"app", L"title", L"", L""}), "a reused id was rejected");

    std::vector<dx::NoticeKey> more;
    for (unsigned id = 1001; id <= 1600; ++id) more.emplace_back(id, now);
    history.remove(more);
    require(history.ignored.size() == 1000 && history.ignored.back() == more.back(),
        "the ignored list must keep its newest 1000 entries");
}

std::string readFixture(const dx::fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    require(static_cast<bool>(stream), "could not read test fixture");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void checkStoredValues(const dx::fs::path& directory) {
    const auto fixture = directory / "input.json";
    const auto exported = directory / "exported.json";

    dx::Config current;
    current.city = L"keep";
    for (const auto json : {R"({})", R"({"name":"other-tool","version":"1.0"})"}) {
        writeFixture(fixture, json);
        require(!dx::Config::importFrom(fixture, current, true), "a file without any setting was imported");
        require(current.city == L"keep", "a rejected import overwrote the current settings");
        dx::Config stored;
        require(dx::Config::importFrom(fixture, stored), "startup loading of settings.json changed");
    }
    for (const auto json : {R"({"schemaVersion":1})", R"({"light":true})"}) {
        writeFixture(fixture, json);
        require(dx::Config::importFrom(fixture, current, true), "a settings file was rejected");
    }

    for (const auto [stored, loaded] : {std::pair{32, 32}, std::pair{40, 32}, std::pair{10, 16}}) {
        dx::Config corner;
        corner.corner = stored;
        require(corner.exportTo(exported) && dx::Config::importFrom(exported, corner), "corner fixture failed");
        require(corner.corner == loaded, "corner radius does not match the 16..32 slider");
    }

    const dx::Config defaults;
    require(defaults.pins.size() == 2 && defaults.pins[0].ends_with(L"explorer.exe") &&
        defaults.pins[1].ends_with(L"notepad.exe"), "first run and reset must have the default pins");
    dx::Config display;
    display.shellDisplay=L"test-display-interface";
    require(display.exportTo(exported) && dx::Config::importFrom(exported, current) &&
        current.shellDisplay==display.shellDisplay && dx::configEffects(defaults,current).display,
        "saved display choice did not round-trip");
    dx::Config pins;
    writeFixture(fixture, R"({"light":true})");
    require(dx::Config::importFrom(fixture, pins) && pins.pins == defaults.pins, "file without pins lost the defaults");
    writeFixture(fixture, R"({"pins":[]})");
    require(dx::Config::importFrom(fixture, pins) && pins.pins.empty(), "removed pins came back");
    require(pins.exportTo(exported) && dx::Config::importFrom(exported, pins) && pins.pins.empty(),
        "removed pins came back after saving");

    dx::Config layout;
    layout.layoutMode=static_cast<int>(dx::LayoutMode::game);
    layout.layoutApps[1]=L"example-game.exe";
    require(layout.exportTo(exported) && dx::Config::importFrom(exported, current) &&
        current.layoutMode==layout.layoutMode && current.layoutApps==layout.layoutApps,"layout settings did not round-trip");
    require(layout.exportLayout(fixture) && dx::Config::importLayout(fixture)==layout.layoutMode,
        "shared layout did not round-trip");
    require(readFixture(fixture).find("example-game")==std::string::npos,"shared layout leaked an application rule");
    require(defaults.autoScene && defaults.autoTopologyRestore && defaults.topologyProfiles.empty(), "the first scene settings");
    writeFixture(fixture, R"({"schemaVersion":1,"layoutMode":3,"autoScene":1})");
    require(dx::Config::importFrom(fixture, current) && current.layoutMode==static_cast<int>(dx::LayoutMode::simple) &&
        current.autoScene && current.autoTopologyRestore && current.topologyProfiles.empty() &&
        current.ignored==std::vector<std::wstring>{L"autoScene"}, "settings from before there were scenes");
    layout.layoutMode=static_cast<int>(dx::LayoutMode::battery);
    layout.autoScene=layout.autoTopologyRestore=false;
    require(layout.exportTo(exported) && dx::Config::importFrom(exported, current) && current.layoutMode==5 &&
        !current.autoScene && !current.autoTopologyRestore, "a locked scene did not round-trip");
    require(layout.exportLayout(fixture) && dx::Config::importLayout(fixture)==5, "a new shared layout did not round-trip");
    for(const auto json:{R"({"layoutVersion":1,"mode":6})",R"({"layoutVersion":1,"mode":3.5})",R"({"layoutVersion":2,"mode":1})",R"({"schemaVersion":1})"}){
        writeFixture(fixture,json);
        require(!dx::Config::importLayout(fixture),"an incompatible profile was imported");
    }
}

// The places of the bar, the Dock and the widgets for each set of displays.
void checkTopologies(const dx::fs::path& fixture, const dx::fs::path& exported) {
    const std::wstring desk=L"0123456789abcdef", road=L"fedcba9876543210";
    dx::Config config;
    config.shellDisplay=L"desk-display";
    config.dockAlways=config.dockWorkArea=true;
    auto& clock=config.widget(dx::BuiltInWidget::clock);
    clock.shown=true;clock.automatic=false;clock.monitor=L"desk-display";clock.x=30;clock.y=40;clock.opacity=70;
    config.pluginWidgets={{L"sample.player",L"main",L"desk-display",5,6,300,200,true,LR"({"a":1})",L"wide"}};
    auto& behind=config.widget(dx::BuiltInWidget::weather);
    behind=clock;behind.id=L"weather-1";behind.kind=dx::BuiltInWidget::weather;
    config.widget(dx::BuiltInWidget::clock).stackId=behind.stackId=L"stack-1";
    behind.stackOrder=1;behind.stackActive=false;
    dx::saveTopologySnapshot(config.topologyProfiles,dx::captureTopology(config,desk));
    dx::Config read;
    require(config.exportTo(exported) && dx::Config::importFrom(exported,read) && read.ignored.empty() &&
        read.topologyProfiles==config.topologyProfiles, "saved displays did not round-trip");

    dx::Config scenes=config;
    scenes.video=L"C:\\night.mp4";
    scenes.ownScenes={dx::captureOwnScene(scenes,L"夜"),dx::captureOwnScene(config,L"昼")};
    scenes.ownScenes[0].at=18*60+30;
    require(scenes.exportTo(exported) && dx::Config::importFrom(exported,read) && read.ignored.empty() &&
        read.ownScenes==scenes.ownScenes, "the scenes of the user did not round-trip");
    writeFixture(fixture, R"({"ownScenes":[7,{"name":"  "},{"name":"a","at":5000,"tint":99,"pins":[1,"x.exe"]}]})");
    require(dx::Config::importFrom(fixture,read) && read.ignored==std::vector<std::wstring>{L"ownScenes"} && read.ownScenes.size()==1 &&
        read.ownScenes[0].at<24*60 && read.ownScenes[0].pins==std::vector<std::wstring>{L"x.exe"}, "unusable scenes were not left out");
    require(config.exportTo(exported) && dx::Config::importFrom(exported,read), "the settings could not be read again");

    // Elsewhere. What is no place, such as the look and a plugin's own settings, stays as it is now.
    read.shellDisplay.clear();read.dockAlways=read.dockWorkArea=false;
    auto& moved=read.widget(dx::BuiltInWidget::clock);
    moved.shown=false;moved.automatic=true;moved.monitor.clear();moved.x=moved.y=0;moved.opacity=50;
    dx::clearStack(moved);dx::clearStack(read.widget(dx::BuiltInWidget::weather));
    read.pluginWidgets[0].monitor.clear();read.pluginWidgets[0].x=99;read.pluginWidgets[0].width=240;
    read.pluginWidgets[0].visible=false;read.pluginWidgets[0].style=L"small";
    const auto away=dx::captureTopology(read,road);
    auto places=away;
    require(!dx::applyTopologySnapshot(read.topologyProfiles,road,places) && places==away, "unknown displays changed the places");
    require(dx::applyTopologySnapshot(read.topologyProfiles,desk,places), "known displays were not found");
    dx::restoreTopology(places,read);
    const auto& back=read.widget(dx::BuiltInWidget::clock);
    require(read.shellDisplay==L"desk-display" && read.dockAlways && read.dockWorkArea && back.shown && !back.automatic &&
        back.monitor==L"desk-display" && back.x==30 && back.y==40 && back.opacity==50, "the places did not come back");
    const auto& under=read.widget(dx::BuiltInWidget::weather);
    require(back.stackId==L"stack-1" && back.stackActive && under.stackId==L"stack-1" && under.stackOrder==1 && !under.stackActive,
        "the stack did not come back");
    const auto& player=read.pluginWidgets[0];
    require(player.monitor==L"desk-display" && player.x==5 && player.width==300 && player.height==200 && player.visible &&
        player.style==L"small" && player.settings==config.pluginWidgets[0].settings, "the widget of a plugin did not come back");

    writeFixture(fixture, R"({"topologyProfiles":[3,{"key":"C:\\Users\\name"},{"key":"0123456789abcdef","dockAlways":"yes",
        "widgets":[{"x":1},{"id":"clock-1","x":99999,"width":9999,"height":10,"corner":9}]},{"key":"0123456789abcdef"}]})");
    require(dx::Config::importFrom(fixture,read) && read.ignored==std::vector<std::wstring>{L"topologyProfiles"} &&
        read.topologyProfiles.size()==1 && !read.topologyProfiles[0].dockAlways && read.topologyProfiles[0].widgets.size()==1,
        "unusable displays were not left out");
    const auto& odd=read.topologyProfiles[0].widgets[0];
    require(odd.x==32000 && odd.width==0 && odd.height==0 && odd.corner==3 && odd.visible, "a place was not kept in range");
    std::string many=R"({"topologyProfiles":[)";
    for(int i=0;i<20;++i)many+=(i?",":"")+std::string(R"({"key":"00000000000000)")+std::to_string(10+i)+"\"}";
    writeFixture(fixture,many+"]}");
    require(dx::Config::importFrom(fixture,read) && read.ignored.empty() &&
        read.topologyProfiles.size()==dx::topologyProfileLimit, "the number of saved displays is not bounded");
}

void checkSafeModeSave(const dx::fs::path& directory) {
    // A fresh folder: files set aside by an earlier run would be counted again.
    const auto folder = directory / "safe-save";
    dx::fs::remove_all(folder);
    dx::fs::create_directories(folder);
    const auto settings = folder / "settings.json";
    const auto backup = folder / "settings.json.bak";
    const auto setAside = [&] {
        std::vector<std::string> contents;
        for (const auto& entry : dx::fs::directory_iterator(folder))
            if (entry.path().filename().wstring().starts_with(L"settings.json.invalid-"))
                contents.push_back(readFixture(entry.path()));
        return contents;
    };
    const std::string good = R"({"persistNotices":true})";

    require(!dx::Config::stored(settings).persistNotices, "no settings must mean no saved history");
    writeFixture(backup, good);
    writeFixture(settings, "{");
    require(dx::Config::stored(settings).persistNotices, "unreadable settings must fall back to the backup");

    require(dx::Config{}.replaceFile(settings), "could not replace unreadable settings");
    require(readFixture(backup) == good, "unreadable settings replaced the last good backup");
    require(setAside() == std::vector<std::string>{"{"}, "unreadable settings were not set aside");
    require(!dx::Config::stored(settings).persistNotices, "readable settings must win over the backup");
    const auto replaced = readFixture(settings);
    require(dx::Config{}.replaceFile(settings) && readFixture(backup) == replaced, "readable settings must become the backup");
    require(setAside().size() == 1, "readable settings were set aside");

    const std::string partly = R"({"light":true,"city":5})";
    writeFixture(settings, partly);
    require(dx::Config{}.replaceFile(settings) && readFixture(backup) == replaced, "partly usable settings replaced the backup");
    const auto both = setAside();
    require(both.size() == 2 && std::count(both.begin(), both.end(), partly) == 1, "partly usable settings were not set aside");
}

void checkEffects() {
    const dx::Config defaults;
    for (const auto [stored, requested, kept] : {std::tuple{false, false, false}, std::tuple{false, true, true},
            std::tuple{true, false, true}, std::tuple{true, true, true}}) {
        dx::Config file, next;
        file.persistNotices = stored;
        next.persistNotices = requested;
        dx::keepSavedHistory(file, next);
        require(next.persistNotices == kept, "safe mode must keep the stored history setting on");
    }

    const auto none = dx::configEffects(defaults, defaults);
    require(!none.history && !none.eraseHistory && !none.notifications && !none.display && !none.reserve &&
        !none.hideTaskbar && !none.clocks && !none.dockSpace, "unchanged settings must not re-apply anything");

    dx::Config overlaid;
    require(!overlaid.dockWorkArea, "the Dock must overlay windows unless asked to reserve");
    dx::Config reserving;
    reserving.dockWorkArea = true;
    require(dx::configEffects(overlaid, reserving).dockSpace && dx::configEffects(reserving, overlaid).dockSpace,
        "a change of the Dock work area was not re-applied");

    dx::Config active;
    active.persistNotices = active.notificationAccess = true;
    active.uiScale = 120;
    active.reserveTop = active.hideTaskbar = active.showAdditionalClocks = false;

    const auto reset = dx::configEffects(active, defaults);
    require(reset.history && reset.eraseHistory, "reset must stop saving history, after asking");
    require(reset.notifications, "reset must stop reading notifications");
    require(reset.display && reset.reserve && reset.hideTaskbar && reset.clocks, "reset left the old layout");

    const auto enable = dx::configEffects(defaults, active);
    require(enable.history && !enable.eraseHistory && enable.notifications, "import must start history and access");
    require(enable.display && enable.reserve && !enable.hideTaskbar && enable.clocks, "import left the old layout");

    dx::Config face;
    face.face = L"Meiryo UI";
    require(dx::configEffects(defaults, face).display, "a font change must rebuild fonts");
}

void checkProfiles(const dx::fs::path& directory) {
    using dx::DataProfile;
    std::vector<std::wstring> normal{L"--settings"}, development{L"--dev-profile", L"--settings"};
    std::vector<std::wstring> misplaced{L"--settings", L"--dev-profile"}, duplicate{L"--dev-profile", L"--dev-profile"};
    require(dx::takeDataProfile(normal) == DataProfile::product && normal.size() == 1, "product must remain the default");
    require(dx::takeDataProfile(development) == DataProfile::development && development == normal, "explicit prefix was not consumed");
    require(!dx::takeDataProfile(misplaced) && !dx::takeDataProfile(duplicate), "invalid profile flags were accepted");
    require(dx::profileDirectory({}, DataProfile::development).empty(), "missing data root must not select a relative path");

    const auto product = dx::profileDirectory(directory, DataProfile::product);
    const auto dev = dx::profileDirectory(directory, DataProfile::development);
    require(product == directory / "DesktopExtension" && dev == directory / "DesktopExtension.Dev", "profile directories overlap");
    dx::fs::create_directories(product);
    dx::fs::create_directories(dev);
    const std::string legacy = R"({"light":true})";
    writeFixture(product / "settings.json", legacy);
    writeFixture(product / "settings.json.bak", "product backup");
    writeFixture(product / "notification-history.dat", "product history");
    writeFixture(product / "diagnostics.log", "product log");

    dx::Config settings;
    require(dx::Config::importFrom(product / "settings.json", settings) && settings.light,
        "default profile could not read legacy settings");
    writeFixture(dev / "settings.json", R"({"light":false})");
    settings.light = true;
    settings.uiScale = 125;
    require(settings.exportTo(dev / "settings.json"), "could not save development settings");
    dx::Config reloaded;
    require(dx::Config::importFrom(dev / "settings.json", reloaded) && reloaded.light && reloaded.uiScale == 125,
        "development settings did not round-trip");
    require(readFixture(dev / "settings.json.bak") == R"({"light":false})", "development backup missing");
    require(readFixture(product / "settings.json") == legacy &&
        readFixture(product / "settings.json.bak") == "product backup" &&
        readFixture(product / "notification-history.dat") == "product history" &&
        readFixture(product / "diagnostics.log") == "product log", "development save altered product files");
}

// Whoever finds the log full moves it aside, and only one may: a second one would put the few lines of the new
// log in the place of the old one.
void checkLogRotation(const dx::fs::path& directory) {
    // Windows finds the folder of the data below this one. Nothing is written before it is known to have moved.
    const auto local = directory / "AppData" / "Local";
    dx::fs::create_directories(local);
    require(SetEnvironmentVariableW(L"USERPROFILE", directory.c_str()), "could not redirect the data folder");
    PWSTR found{};
    const bool known = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &found));
    const bool moved = known && dx::fs::path(found) == local;
    CoTaskMemFree(found);
    require(moved, "the log would not be in the folder of the test");
    dx::setDataProfile(dx::DataProfile::development);
    const auto log = dx::dataPath() / "diagnostics.log", previous = dx::dataPath() / "diagnostics.previous.log";
    for (int round = 0; round < 40; ++round) {
        std::error_code error;
        dx::fs::remove(previous, error);
        writeFixture(log, std::string(513 * 1024, 'x'));
        std::atomic<bool> go{};
        std::vector<std::thread> threads;
        for (int i = 0; i < 8; ++i) threads.emplace_back([&] {
            while (!go) std::this_thread::yield();
            dx::log(L"a line");
        });
        go = true;
        for (auto& thread : threads) thread.join();
        const auto moved = dx::fs::file_size(previous, error);
        require(!error && moved == 513 * 1024, "the full log was replaced by the new one");
        const auto lines = readFixture(log);
        require(lines.find("xx") == std::string::npos && std::count(lines.begin(), lines.end(), '\n') == 8,
            "a line was lost while the log was moved");
    }
}

std::vector<dx::fs::path> filesContaining(const dx::fs::path& directory, std::wstring_view part) {
    std::vector<dx::fs::path> result;
    for (const auto& entry : dx::fs::directory_iterator(directory))
        if (entry.path().filename().wstring().find(part) != std::wstring::npos) result.push_back(entry.path());
    return result;
}

bool holdReplacement{};
HANDLE heldReplacement{INVALID_HANDLE_VALUE};

// The documented result of ERROR_UNABLE_TO_MOVE_REPLACEMENT_2: the original already has the backup
// name, the new data still has its temporary name and nothing is left at the target.
BOOL WINAPI partialReplace(LPCWSTR replaced, LPCWSTR replacement, LPCWSTR backup, DWORD, LPVOID, LPVOID) {
    MoveFileExW(replaced, backup, MOVEFILE_REPLACE_EXISTING);
    if (holdReplacement) heldReplacement = CreateFileW(replacement, GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    SetLastError(ERROR_UNABLE_TO_MOVE_REPLACEMENT_2);
    return FALSE;
}

// As on ReFS, which takes the new file only without the attributes of the old one.
std::vector<DWORD> replaceFlags;
void* realReplace{};
BOOL WINAPI mergeRefused(LPCWSTR replaced, LPCWSTR replacement, LPCWSTR backup, DWORD flags, LPVOID a, LPVOID b) {
    replaceFlags.push_back(flags);
    if (flags & REPLACEFILE_IGNORE_MERGE_ERRORS)
        return reinterpret_cast<decltype(&ReplaceFileW)>(realReplace)(replaced, replacement, backup, flags, a, b);
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

bool writeThrough(decltype(&ReplaceFileW) replacement, const dx::fs::path& path, const std::string& bytes) {
    DWORD protect{};
    require(VirtualProtect(&__imp_ReplaceFileW, sizeof(void*), PAGE_READWRITE, &protect), "could not patch ReplaceFileW");
    void* const original = __imp_ReplaceFileW;
    __imp_ReplaceFileW = reinterpret_cast<void*>(replacement);
    realReplace = original;
    const bool result = dx::atomicWrite(path, bytes, true);
    __imp_ReplaceFileW = original;
    VirtualProtect(&__imp_ReplaceFileW, sizeof(void*), protect, &protect);
    return result;
}

bool writeWithPartialFailure(const dx::fs::path& path, const std::string& bytes) {
    return writeThrough(&partialReplace, path, bytes);
}

void checkRefusedMerge(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto target = directory / "settings.json";
    const auto backup = directory / "settings.json.bak";
    writeFixture(target, "old");
    require(writeThrough(&mergeRefused, target, "new"), "refused merge: the new data was not saved");
    require(replaceFlags == std::vector<DWORD>{0, REPLACEFILE_IGNORE_MERGE_ERRORS}, "refused merge: wrong attempts");
    require(readFixture(target) == "new" && readFixture(backup) == "old", "refused merge: wrong contents");

    // A file that may not be written stays as it is, with either attempt.
    require(SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_READONLY), "could not protect the file");
    const bool saved = dx::atomicWrite(target, "newer", true);
    SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
    require(!saved && readFixture(target) == "new", "a protected file was replaced or reported as saved");
    require(filesContaining(directory, L".tmp-").empty(), "refused merge: a temporary file was left behind");
}

ULONGLONG WINAPI fixedTicks() { return 1234; }

void checkTempCollision(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto target = directory / "settings.json";
    const auto temp = directory / (L"settings.json.tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-1234");
    auto another = temp;
    another += L"-1";
    writeFixture(target, "original");
    writeFixture(temp, "recovery");
    writeFixture(another, "pending");

    DWORD protect{};
    require(VirtualProtect(&__imp_GetTickCount64, sizeof(void*), PAGE_READWRITE, &protect), "could not fix ticks");
    void* const original = __imp_GetTickCount64;
    __imp_GetTickCount64 = reinterpret_cast<void*>(&fixedTicks);
    const bool saved = dx::atomicWrite(target, "current", true);
    __imp_GetTickCount64 = original;
    VirtualProtect(&__imp_GetTickCount64, sizeof(void*), protect, &protect);

    require(saved && readFixture(target) == "current" && readFixture(directory / "settings.json.bak") == "original",
        "collision: wrong settings or backup");
    require(readFixture(temp) == "recovery" && readFixture(another) == "pending" &&
        filesContaining(directory, L".tmp-").size() == 2, "collision: temporary files changed");
}

void checkPartialReplace(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto target = directory / "settings.json";
    const auto backup = directory / "settings.json.bak";

    writeFixture(target, "old");
    holdReplacement = false;
    require(writeWithPartialFailure(target, "new"), "partial replace: the new data was not moved into place");
    require(readFixture(target) == "new" && readFixture(backup) == "old", "partial replace: wrong contents");
    require(filesContaining(directory, L".tmp-").empty(), "partial replace: a temporary file was left behind");

    writeFixture(target, "old");
    holdReplacement = true;
    const bool saved = writeWithPartialFailure(target, "new");
    require(heldReplacement != INVALID_HANDLE_VALUE, "could not hold the replacement file");
    CloseHandle(heldReplacement);
    require(!saved, "unmovable replacement: reported success");
    require(readFixture(target) == "old", "unmovable replacement: the previous file was not restored");
    const auto kept = filesContaining(directory, L".tmp-");
    require(kept.size() == 1 && readFixture(kept.front()) == "new", "unmovable replacement: the new data was deleted");
}

void checkMissingSettings(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto path = directory / "settings.json";
    const auto backup = directory / "settings.json.bak";

    std::wstring_view problem;
    auto config = dx::Config::loadFrom(directory, &problem);
    require(config.hideTaskbar && config.reserveTop && !config.light && problem.empty() && !dx::fs::exists(path),
        "an empty directory must give first-run defaults");

    const std::string saved = R"({"light":true,"hideTaskbar":false})";
    writeFixture(backup, saved);
    config = dx::Config::loadFrom(directory, &problem);
    require(config.light && !config.hideTaskbar, "the backup was ignored while settings.json was missing");
    require(!problem.empty() && readFixture(backup) == saved, "the backup was changed or its use not reported");

    writeFixture(path, R"({"uiScale":90})");
    problem = {};
    config = dx::Config::loadFrom(directory, &problem);
    require(config.uiScale == 90 && !config.light && problem.empty(), "settings.json must win over its backup");

    writeFixture(path, "{");
    config = dx::Config::loadFrom(directory, &problem);
    require(config.light && !config.hideTaskbar && !problem.empty(), "damaged settings did not use the backup");
    dx::Config rewritten;
    require(dx::Config::importFrom(path, rewritten) && rewritten.light && readFixture(backup) == saved &&
        filesContaining(directory, L".invalid-").size() == 1, "damaged settings were not set aside and rewritten");

    // One value of another kind: the rest is used, not the backup, and the file is kept as it was.
    const auto partly = directory / "partly";
    dx::fs::create_directories(partly);
    const std::string odd = R"({"uiScale":90,"hideTaskbar":true,"pins":[{"path":"a"}]})";
    writeFixture(partly / "settings.json", odd);
    writeFixture(partly / "settings.json.bak", saved);
    problem = {};
    dx::Config::Unread unread;
    config = dx::Config::loadFrom(partly, &problem, &unread);
    require(config.uiScale == 90 && config.hideTaskbar && !config.light && config.pins.empty() && !unread,
        "one value of another kind took the other settings along");
    require(!problem.empty(), "a value that was left out was not reported"); // An update is not confirmed then.
    require(readFixture(partly / "settings.json.bak") == saved, "partly usable settings pushed out the backup");
    require(config.saveTo(partly, unread) && config.saveTo(partly, unread), "partly usable settings could not be saved");
    const auto original = filesContaining(partly, L".invalid-");
    require(original.size() == 1 && readFixture(original.front()) == odd, "two saves lost the value that was left out");
    problem = {};
    config = dx::Config::loadFrom(partly, &problem);
    require(config.uiScale == 90 && problem.empty() && filesContaining(partly, L".invalid-").size() == 1,
        "the repaired settings were reported again");
    dx::fs::remove(partly / "settings.json");
    writeFixture(partly / "settings.json.bak", odd);
    config = dx::Config::loadFrom(partly, &problem, &unread);
    require(config.uiScale == 90 && unread.backup && config.saveTo(partly, unread) && config.saveTo(partly, unread) &&
        filesContaining(partly, L".bak.invalid-").size() == 1, "a partly usable backup was pushed out");
    // Both files at once: nothing may depend on a save before the program ends.
    writeFixture(partly / "settings.json", "{");
    writeFixture(partly / "settings.json.bak", odd);
    config = dx::Config::loadFrom(partly, &problem, &unread);
    require(config.uiScale == 90 && !unread && filesContaining(partly, L".bak.invalid-").size() == 2 &&
        dx::Config::importFrom(partly / "settings.json", rewritten) && rewritten.uiScale == 90 && rewritten.ignored.empty(),
        "a partly usable backup was not set aside with the damaged settings");
    // The new file cannot be written: the old one stays, and the next start reads the same.
    writeFixture(partly / "settings.json", odd);
    const HANDLE pinned = CreateFileW((partly / "settings.json").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, 0, nullptr);
    require(pinned != INVALID_HANDLE_VALUE, "could not hold the settings");
    config = dx::Config::loadFrom(partly, &problem, &unread);
    CloseHandle(pinned);
    require(config.uiScale == 90 && unread.settings && readFixture(partly / "settings.json") == odd,
        "settings that could not be rewritten were moved away");

    const auto broken = directory / "broken-backup";
    dx::fs::create_directories(broken);
    writeFixture(broken / "settings.json.bak", "{");
    problem = {};
    config = dx::Config::loadFrom(broken, &problem);
    require(!config.hideTaskbar && !config.reserveTop && !problem.empty(),
        "an unreadable backup without settings.json was not reported or made safe");
    require(!dx::fs::exists(broken / "settings.json") && readFixture(broken / "settings.json.bak") == "{",
        "the unreadable backup was changed");
}

// Settings of a later version, as after going back to this one. They are whole, so nothing sets them aside or
// writes over them until the user imports or resets.
void checkNewerSettings(const dx::fs::path& directory) {
    const std::string newer = R"({"schemaVersion":2,"light":true,"hideTaskbar":true,"enabledPlugins":["a.b"]})";
    const std::string older = R"({"schemaVersion":1,"light":true,"uiScale":90,"enabledPlugins":["a.b"]})";
    dx::fs::remove_all(directory); // Files set aside by an earlier run would be counted again.
    int number{};
    const auto begin = [&](const char* settings, const char* spare) {
        const auto folder = directory / std::to_string(++number);
        dx::fs::create_directories(folder);
        if (settings) writeFixture(folder / "settings.json", settings);
        if (spare) writeFixture(folder / "settings.json.bak", spare);
        return folder;
    };
    struct Case { const char *settings, *spare; bool keepBackup; };
    for (const auto& each : {Case{newer.c_str(), nullptr, false}, Case{newer.c_str(), older.c_str(), false},
             Case{newer.c_str(), newer.c_str(), true}, Case{nullptr, newer.c_str(), true}, Case{"{", newer.c_str(), true}}) {
        const auto folder = begin(each.settings, each.spare);
        const auto path = folder / "settings.json";
        const auto backup = folder / "settings.json.bak";
        const auto unchanged = [&] {
            return dx::fs::exists(path) == (each.settings != nullptr) && dx::fs::exists(backup) == (each.spare != nullptr) &&
                (!each.settings || readFixture(path) == each.settings) && (!each.spare || readFixture(backup) == each.spare) &&
                filesContaining(folder, L".invalid-").empty();
        };
        std::wstring_view problem;
        dx::Config::Unread unread;
        for (int start = 0; start < 2; ++start) {
            problem = {};
            unread = {};
            auto config = dx::Config::loadFrom(folder, &problem, &unread);
            require(!config.light && !config.hideTaskbar && !config.reserveTop && config.plugins.empty() && !problem.empty(),
                "settings of a newer version did not give safe defaults");
            require(unread.newer && unread.backup == each.keepBackup && unread && unchanged(),
                "loading changed the settings of a newer version");
            config.uiScale = 110;
            require(!config.saveTo(folder, unread) && !config.saveTo(folder, unread) && unread.newer && unchanged(),
                "a save wrote over the settings of a newer version");
        }
        // The user replaces them: whatever was there is kept under another name, and saving goes on.
        dx::Config chosen;
        chosen.uiScale = 120;
        require(chosen.replaceFile(path), "settings of a newer version could not be replaced on request");
        unread.newer = false;
        require(chosen.saveTo(folder, unread) && chosen.saveTo(folder, unread) && !unread, "saving did not go on");
        std::vector<std::string> kept;
        for (const auto& file : filesContaining(folder, L".invalid-")) kept.push_back(readFixture(file));
        const auto written = std::count_if(kept.begin(), kept.end(), [&](const auto& text) { return text == newer; });
        const auto given = (each.settings && newer == each.settings ? 1 : 0) + (each.spare && newer == each.spare ? 1 : 0);
        require(written == given, "the newer settings were lost");
        problem = {};
        const auto config = dx::Config::loadFrom(folder, &problem);
        require(config.uiScale == 120 && problem.empty(), "the chosen settings were not read");
    }
    // What only looks like a version is damage, as before.
    for (const auto* text : {R"({"schemaVersion":1.5,"light":true})", R"({"schemaVersion":-1,"light":true})",
             R"({"schemaVersion":"2","light":true})"}) {
        const auto folder = begin(text, older.c_str());
        dx::Config::Unread unread;
        const auto config = dx::Config::loadFrom(folder, nullptr, &unread);
        require(config.uiScale == 90 && !unread && filesContaining(folder, L".invalid-").size() == 1,
            "an impossible version was taken for a newer one");
    }
    dx::Config untouched;
    const auto file = begin(newer.c_str(), nullptr) / "settings.json";
    require(!dx::Config::importFrom(file, untouched) && !dx::Config::importFrom(file, untouched, true),
        "settings of a newer version were imported");
}

// Another program, such as a virus scanner or a backup, has the file open and lets nobody read it.
void checkHeldSettings(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto path = directory / "settings.json";
    const auto backup = directory / "settings.json.bak";
    const std::string newest = R"({"light":true,"uiScale":120})", older = R"({"light":true,"uiScale":90})";
    writeFixture(path, newest);
    writeFixture(backup, older);
    const auto holdFile = [](const dx::fs::path& target) {
        const HANDLE file = CreateFileW(target.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(file != INVALID_HANDLE_VALUE, "could not hold the settings file");
        return file;
    };
    const auto hold = [&] { return holdFile(path); };

    std::wstring_view problem;
    dx::Config::Unread unread;
    {
        const HANDLE file = hold();
        std::jthread release([file] { Sleep(200); CloseHandle(file); });
        const auto config = dx::Config::loadFrom(directory, &problem, &unread);
        require(config.uiScale == 120 && problem.empty() && !unread, "settings held for a moment were not waited for");
    }
    require(readFixture(path) == newest && readFixture(backup) == older && filesContaining(directory, L".invalid-").empty(),
        "settings held for a moment were changed");

    const HANDLE file = hold();
    auto config = dx::Config::loadFrom(directory, &problem, &unread);
    require(config.uiScale == 90 && !problem.empty() && unread, "held settings did not fall back to the backup");
    config.uiScale = 100;
    require(!config.saveTo(directory, unread) && unread, "held settings were replaced unseen");
    CloseHandle(file);
    require(readFixture(path) == newest && readFixture(backup) == older, "held settings or their backup were changed");

    require(config.saveTo(directory, unread) && !unread, "released settings could not be saved");
    const auto kept = filesContaining(directory, L".invalid-");
    require(kept.size() == 1 && readFixture(kept.front()) == newest, "settings that were never read were lost");
    dx::Config saved;
    require(dx::Config::importFrom(path, saved) && saved.uiScale == 100, "the new settings were not written");
    require(config.saveTo(directory, unread) && filesContaining(directory, L".invalid-").size() == 1,
        "a later save set the settings aside again");

    // The backup is the only one with the settings, and it is the one that is held.
    for (const bool damaged : {false, true}) {
        const auto folder = directory / (damaged ? "damaged" : "missing");
        dx::fs::create_directories(folder);
        const auto spare = folder / "settings.json.bak";
        writeFixture(spare, older);
        if (damaged) writeFixture(folder / "settings.json", "{");
        const HANDLE kept = holdFile(spare);
        auto defaults = dx::Config::loadFrom(folder, &problem, &unread);
        require(!defaults.light && !defaults.hideTaskbar && !problem.empty() && unread, "a held backup went unnoticed");
        require(damaged == dx::fs::exists(folder / "settings.json") && filesContaining(folder, L".invalid-").empty(),
            "defaults were written while the backup was held");
        require(!defaults.saveTo(folder, unread) && unread, "a held backup was given up");
        CloseHandle(kept);
        require(defaults.saveTo(folder, unread) && !unread && defaults.saveTo(folder, unread), "defaults could not be saved");
        const auto aside = filesContaining(folder, L".bak.invalid-");
        require(aside.size() == 1 && readFixture(aside.front()) == older, "two saves pushed the only settings out");
        require(filesContaining(folder, L".invalid-").size() == (damaged ? 2u : 1u), "the damaged settings were not kept");
    }
}

dx::Notice recentNotice(unsigned id) {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    const auto time = (static_cast<ULONGLONG>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    return {id, static_cast<long long>(time), L"app", L"title", L"body", L"source"};
}

void checkHistoryWriter(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto file = directory / "test.dat";
    for (int mode : {0, 1, 2}) {
        std::mutex mutex;
        dx::NoticeHistory history;
        for (unsigned i = 0; i < 500; ++i) history.entries.push_back(recentNotice(i));
        std::binary_semaphore started(0), release(0);
        const auto caller = GetCurrentThreadId();
        int writes = 0;
        bool background = true;
        dx::HistoryWriter writer(mutex, history, [] {}, file, [&](auto& copy, const auto& where) {
            background = background && caller != GetCurrentThreadId();
            if (++writes == 1) {
                started.release();
                if (!release.try_acquire_for(std::chrono::seconds(5))) background = false;
                if (mode == 2) return false;
            }
            return copy.save(where);
        });
        {
            std::lock_guard lock(mutex);
            writer.enable(true);
        }
        require(started.try_acquire_for(std::chrono::seconds(5)), "writer did not start");
        if (mode != 2) {
            std::lock_guard lock(mutex); // The slow save cannot hold this lock.
            for (int i = 0; i < 50; ++i) {
                const auto& first = history.entries.front();
                history.remove({{first.id, first.time}});
                writer.changed();
            }
            if (mode == 1) {
                writer.enable(false);
                writer.enable(true);
            }
            history.entries.push_front(recentNotice(501));
            writer.changed();
        }
        release.release();
        writer.finish();
        require(background && writes == 2, "UI blocked, saves not coalesced, or shutdown retry lost");
        dx::NoticeHistory read;
        require(read.load(file) && read.entries.size() == history.entries.size() &&
            read.entries.front().id == history.entries.front().id && read.ignored == history.ignored,
            "a stale snapshot replaced the newest history");
    }
    std::mutex mutex;
    dx::NoticeHistory history;
    dx::HistoryWriter writer(mutex, history, [] {}, file);
    {
        std::lock_guard lock(mutex);
        writer.enable(true);
        writer.enable(false);
    }
    writer.finish();
    require(!dx::fs::exists(file), "turning persistence off must end with removal");
}

// The end of a Windows session relies on this wait: bounded, and it leaves the writer in use.
void checkHistoryWait(const dx::fs::path& directory) {
    using namespace std::chrono_literals;
    dx::fs::create_directories(directory);
    const auto file = directory / "test.dat";
    std::mutex mutex;
    dx::NoticeHistory history;
    history.entries.push_back(recentNotice(1));
    std::binary_semaphore started(0), release(0);
    bool first = true, released = false;
    dx::HistoryWriter writer(mutex, history, [] {}, file, [&](auto& copy, const auto& where) {
        if (std::exchange(first, false)) {
            started.release();
            released = release.try_acquire_for(5s);
        }
        return copy.save(where);
    });
    require(writer.wait(0ms), "a writer that was never enabled has nothing to wait for");
    {
        std::lock_guard lock(mutex);
        writer.enable(true);
    }
    require(started.try_acquire_for(5s), "writer did not start");
    {
        std::lock_guard lock(mutex);
        writer.enable(false); // The erase has to follow the save that is under way.
    }
    const auto from = std::chrono::steady_clock::now();
    require(!writer.wait(200ms), "a stuck save was reported as written");
    const auto waited = std::chrono::steady_clock::now() - from;
    require(waited >= 150ms && waited < 4s, "the wait did not keep to its limit");
    {
        // Takes the mutex before the save goes on, so the wait must not hold it.
        std::jthread other([&] {
            std::this_thread::sleep_for(100ms);
            { std::lock_guard lock(mutex); }
            release.release();
        });
        require(writer.wait(4s) && !dx::fs::exists(file), "the history was not erased when the wait returned");
    }
    require(released, "the wait blocked the thread that needed the mutex");
    // A cancelled session end or a normal exit comes after the wait.
    {
        std::lock_guard lock(mutex);
        writer.enable(true);
        history.entries.push_back(recentNotice(2));
        writer.changed();
    }
    writer.finish();
    dx::NoticeHistory read;
    require(read.load(file) && read.entries.size() == 1 && read.entries.front().id == 2,
        "the writer stopped saving after a wait");

    for (const bool recovers : {true, false}) {
        int writes = 0;
        dx::HistoryWriter failing(mutex, history, [] {}, file, [&](auto& copy, const auto& where) {
            return ++writes > 1 && recovers && copy.save(where);
        });
        {
            std::lock_guard lock(mutex);
            failing.enable(true);
        }
        require(failing.wait(5s) == recovers && writes == 2, "a failed save was not tried once more");
    }
}

// Turned off while another program has the file open: it goes later, and what was in it never comes back.
void checkHistoryLeft(const dx::fs::path& directory) {
    using namespace std::chrono_literals;
    dx::fs::remove_all(directory);
    dx::fs::create_directories(directory);
    const auto file = directory / "test.dat";
    // A deleted file can stay for a moment, and refuse every question, while a scanner still has it open.
    const auto there = [](const dx::fs::path& path) {
        return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES || GetLastError() == ERROR_ACCESS_DENIED;
    };
    const auto ends = [](const auto& state) {
        const auto until = std::chrono::steady_clock::now() + 10s;
        while (state() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(5ms);
        return !state();
    };
    const auto gone = [&](const dx::fs::path& path) { return ends([&] { return there(path); }); };
    const auto openAt = [](const dx::fs::path& path) {
        const auto handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(handle != INVALID_HANDLE_VALUE, "could not hold the history");
        return handle;
    };
    const auto open = [&] { return openAt(file); };
    std::mutex mutex;
    dx::NoticeHistory history;
    const auto turn = [&](dx::HistoryWriter& writer, bool on) {
        std::lock_guard lock(mutex);
        writer.enable(on);
    };
    const auto anyCopy = [&] { return !filesContaining(directory, L".unreadable").empty() || !filesContaining(directory, L".tmp-").empty(); };
    const auto mark = directory / "test.dat.erase"; // Tells the next start that the file was to go.
    {
        dx::HistoryWriter writer(mutex, history, [] {}, file);
        writer.eraseRetry = 10ms;
        history.entries.push_back(recentNotice(1));
        turn(writer, true);
        require(writer.wait(5s) && there(file) && gone(mark), "the history was not saved");
        writeFixture(directory / "test.dat.unreadable", "set aside");
        writeFixture(directory / "test.dat.tmp-1-2", "broken off");
        auto held = open();
        turn(writer, false);
        require(!writer.wait(5s) && there(file) && there(mark),
            "a history that is still there was reported as erased");
        require(ends(anyCopy), "one file in use kept the other copies");
        CloseHandle(held);
        require(gone(file) && writer.wait(5s) && gone(mark), "the erase was not tried again");

        // Turned on again before that: the old notices are replaced, not kept and not set aside.
        history.entries.push_back(recentNotice(2));
        turn(writer, true);
        require(writer.wait(5s), "the history was not saved again");
        {
            std::lock_guard lock(mutex);
            history.unreadable = true; // As after a failed read.
        }
        held = open();
        turn(writer, false);
        require(!writer.wait(5s), "a history that is still there was reported as erased");
        turn(writer, true);
        require(!writer.wait(5s) && there(mark), "a file in use was reported as replaced");
        CloseHandle(held);
        require(writer.wait(5s) && ends(anyCopy) && gone(mark), "the old history was not replaced");
        dx::NoticeHistory read;
        require(read.load(file) && read.entries.empty(), "a removed notice came back");

        // Only a copy is in use: it goes with the first save after that.
        const auto copy = directory / "test.dat.unreadable";
        writeFixture(copy, "set aside");
        held = openAt(copy);
        turn(writer, false);
        require(!writer.wait(5s) && gone(file) && there(copy) && there(mark), "a copy in use was reported as erased");
        turn(writer, true);
        require(writer.wait(5s) && there(file) && there(copy) && gone(mark), "a copy in use stopped the save");
        CloseHandle(held);
        {
            std::lock_guard lock(mutex);
            writer.changed();
        }
        require(writer.wait(5s) && ends(anyCopy), "the copy that was to be erased outlived the next save");
    }
    // A start with it turned off, for a reason the user may not know of: settings that could not be read, or a
    // start for pictures. The history stays, also the copies set aside.
    const auto keep = recentNotice(3);
    const auto save = [&] {
        dx::NoticeHistory kept;
        kept.entries.push_back(keep);
        require(kept.save(file), "could not create the history");
    };
    const auto starts = [&](bool on) {
        history = {};
        dx::HistoryWriter writer(mutex, history, [] {}, file);
        turn(writer, on);
        require(writer.wait(5s), "the start did not finish with the history");
        writer.finish();
    };
    save();
    writeFixture(directory / "test.dat.unreadable", "set aside");
    starts(false);
    dx::NoticeHistory read;
    require(read.load(file) && read.entries.size() == 1 && anyCopy(), "a start erased a history nobody had turned off");
    // Turned off by the user, and in use until the program ends, which does not wait for the next try.
    const auto leave = [&] {
        save();
        history = {};
        dx::HistoryWriter writer(mutex, history, [] {}, file);
        writer.eraseRetry = 1h;
        turn(writer, true);
        require(writer.wait(5s) && history.entries.size() == 1, "the history was not read");
        const auto held = open();
        turn(writer, false);
        require(!writer.wait(5s), "a history that is still there was reported as erased");
        const auto from = std::chrono::steady_clock::now();
        writer.finish();
        require(std::chrono::steady_clock::now() - from < 5s && there(file) && there(mark),
            "the end waited for the next try, or left no mark");
        CloseHandle(held);
    };
    leave();
    starts(false);
    require(gone(file) && ends(anyCopy) && gone(mark), "the next start did not erase the history");
    // Turned on in the settings file before the next start: what was to be erased is not read.
    leave();
    starts(true);
    require(history.entries.empty() && gone(mark), "the next start read a history that was to be erased");
    dx::NoticeHistory replaced;
    require(replaced.load(file) && replaced.entries.empty(), "the history that was to be erased is still stored");
    save();
    starts(true);
    require(history.entries.size() == 1, "a later start did not read its history");
    // A mark that was left behind does not reach a history written after it, by an older version for example.
    for (const bool on : {false, true}) {
        writeFixture(mark, "");
        dx::fs::last_write_time(mark, dx::fs::file_time_type::clock::now() - 1h);
        save();
        starts(on);
        require(there(file) && (!on || history.entries.size() == 1), "an old mark reached a newer history");
    }
}

// Arrivals and removals while the stored history is still being read.
void checkHistoryLoadOverlap(const dx::fs::path& directory) {
    using namespace std::chrono_literals;
    dx::fs::create_directories(directory);
    const auto file = directory / "test.dat";
    auto kept = recentNotice(1), dismissed = recentNotice(2), arrived = recentNotice(3);
    kept.time -= 20;
    dismissed.time -= 10;
    dx::NoticeHistory stored;
    stored.entries = {dismissed, kept};
    require(stored.save(file), "could not create the history");

    std::mutex mutex;
    dx::NoticeHistory history;
    std::binary_semaphore started(0), release(0);
    int loads = 0;
    bool released = false;
    dx::HistoryWriter writer(mutex, history, [&] { ++loads; }, file, {}, [&](auto& disk, const auto& where) {
        const bool loaded = disk.load(where);
        started.release();
        released = release.try_acquire_for(5s);
        return loaded;
    });
    {
        std::lock_guard lock(mutex);
        writer.enable(true);
    }
    require(started.try_acquire_for(5s), "the history was not read");
    {
        std::lock_guard lock(mutex);
        history.entries.push_back(arrived);
        history.remove({{dismissed.id, dismissed.time}});
        writer.changed();
    }
    release.release();
    require(writer.wait(5s) && released && loads == 1, "the first read did not finish");
    const auto merged = [&](const dx::NoticeHistory& value) {
        return value.entries.size() == 2 && value.entries[0].id == arrived.id && value.entries[1].id == kept.id &&
            value.ignored == std::vector<dx::NoticeKey>{{dismissed.id, dismissed.time}};
    };
    {
        std::lock_guard lock(mutex);
        require(merged(history), "the first read lost an arrival or brought a removed notice back");
    }
    dx::NoticeHistory read;
    require(read.load(file) && merged(read), "the merged history was not saved");
}

// Settings that could not be read start with keeping turned off, and leave the file of an earlier run alone. A
// notification that comes before it is turned on again must not take the place of that file.
void checkHistoryTurnedOnLate(const dx::fs::path& directory) {
    using namespace std::chrono_literals;
    dx::fs::create_directories(directory);
    const auto file = directory / "test.dat";
    auto kept = recentNotice(1), arrived = recentNotice(2);
    kept.time -= 20;
    dx::NoticeHistory stored;
    stored.entries = {kept};
    require(stored.save(file), "could not create the history of an earlier run");

    std::mutex mutex;
    dx::NoticeHistory history;
    dx::HistoryWriter writer(mutex, history, [] {}, file);
    {
        std::lock_guard lock(mutex);
        writer.enable(false);
        history.entries.push_back(arrived);
        writer.changed();
        writer.enable(true);
    }
    require(writer.wait(5s), "the history was not saved after it was turned on");
    const auto both = [&](const dx::NoticeHistory& value) {
        return value.entries.size() == 2 && value.entries[0].id == arrived.id && value.entries[1].id == kept.id;
    };
    {
        std::lock_guard lock(mutex);
        require(both(history), "the history of an earlier run was not read once keeping was turned on");
    }
    dx::NoticeHistory read;
    require(read.load(file) && both(read), "the history of an earlier run was overwritten unread");
}

// Every call passes a path: the defaults point at the real profile.
void checkHistory(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto file = directory / "notification-history.dat";
    const auto aside = directory / "notification-history.dat.unreadable";

    dx::NoticeHistory fresh;
    require(!fresh.load(file) && !fresh.unreadable, "a missing history is not a failure");
    fresh.entries.push_back(recentNotice(1));
    require(fresh.save(file) && !dx::fs::exists(aside), "could not create the history");

    writeFixture(file, "junk");
    dx::NoticeHistory history;
    require(!history.load(file) && readFixture(file) == "junk", "a damaged history was accepted or changed");
    history.entries.push_back(recentNotice(2));
    require(history.save(file), "could not save after a failed load");
    require(dx::fs::exists(aside) && readFixture(aside) == "junk", "the next save destroyed the unreadable history");
    require(history.save(file) && readFixture(aside) == "junk", "a later save replaced the preserved history");
    dx::NoticeHistory reloaded;
    require(reloaded.load(file) && !reloaded.unreadable && reloaded.entries.size() == 1 &&
        reloaded.entries.front().id == 2, "the new history did not round-trip");

    // A second failure must not replace the first copy, which may be the larger one.
    const auto second = directory / "notification-history.dat.unreadable-1";
    writeFixture(file, "more junk");
    dx::NoticeHistory again;
    require(!again.load(file) && again.save(file), "could not save after a second failed load");
    require(readFixture(aside) == "junk" && dx::fs::exists(second) && readFixture(second) == "more junk",
        "a second failure replaced the preserved history");

    // Locked at logon: it can be neither read nor moved, so it must survive until it can be moved.
    writeFixture(file, "locked");
    HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(lock != INVALID_HANDLE_VALUE, "could not lock the history");
    dx::NoticeHistory locked;
    const bool loaded = locked.load(file);
    locked.entries.push_back(recentNotice(3));
    const bool replaced = locked.save(file);
    CloseHandle(lock);
    require(!loaded && !replaced && readFixture(file) == "locked", "a locked history was replaced");
    const auto third = directory / "notification-history.dat.unreadable-2";
    require(locked.save(file) && dx::fs::exists(third) && readFixture(third) == "locked",
        "a history that was locked during load was not preserved");

    dx::NoticeHistory::eraseFile(file);
    require(!dx::fs::exists(file) && filesContaining(directory, L".unreadable").empty(),
        "erasing the history left a copy");

    // Erasing after a failed load leaves nothing to set aside, so the next save must still work.
    writeFixture(file, "junk");
    dx::NoticeHistory stale;
    require(!stale.load(file), "a damaged history was accepted");
    dx::NoticeHistory::eraseFile(file);
    require(stale.save(file) && dx::fs::exists(file) && !dx::fs::exists(aside), "an erased history blocked the next save");
    dx::NoticeHistory::eraseFile(file);

    const auto age = [](const dx::fs::path& copy, int days) {
        writeFixture(copy, "preserved");
        dx::fs::last_write_time(copy, dx::fs::file_time_type::clock::now() - std::chrono::hours(24 * days));
    };
    // Each copy expires on its own.
    for (const bool firstExpires : {true, false}) {
        age(aside, firstExpires ? 8 : 6);
        age(second, firstExpires ? 6 : 8);
        dx::NoticeHistory().load(file);
        require(dx::fs::exists(firstExpires ? second : aside), "a preserved history was removed too early");
        require(!dx::fs::exists(firstExpires ? aside : second), "a preserved history outlived the seven days");
    }
}

void checkLauncherUsage(const dx::fs::path& directory) {
    dx::fs::remove_all(directory);
    dx::fs::create_directories(directory);
    std::vector<dx::LauncherUse> uses;
    dx::recordLauncherUse(uses, L"C:\\test\\first.lnk", 100);
    dx::recordLauncherUse(uses, L"C:\\test\\二番目.lnk", 200);
    dx::recordLauncherUse(uses, L"c:\\TEST\\FIRST.LNK", 300);
    dx::recordLauncherUse(uses, L"shell:AppsFolder\\third", 400);
    dx::recordLauncherUse(uses, L"bad\ttarget", 500);
    require(uses.size() == 3 && uses[0].count == 2 && uses[0].last == 300, "one app must be counted once, whatever its case");
    require(dx::frequentTargets(uses, 2) == std::vector<std::wstring>{L"C:\\test\\first.lnk"}, "one opening is not often");
    require(dx::latestTargets(uses) == std::vector<std::wstring>{L"shell:AppsFolder\\third", L"C:\\test\\first.lnk",
        L"C:\\test\\二番目.lnk"}, "the latest app must come first");
    require(dx::saveLauncherUsage(directory, uses), "could not save the usage list");
    auto loaded = dx::loadLauncherUsage(directory);
    require(loaded.size() == 3 && loaded[1].target == L"C:\\test\\二番目.lnk" && loaded[1].count == 1 && loaded[1].last == 200,
        "the usage list changed on disk");
    {
        std::ofstream damaged(directory / dx::launcherUsageFile, std::ios::binary | std::ios::app);
        damaged << "x\t1\ta\n0\t1\ta\n5\t\n3\t900\t\n\xff\n7\t800\tC:\\test\\last.lnk\n";
    }
    loaded = dx::loadLauncherUsage(directory);
    require(loaded.size() == 4 && loaded.back().count == 7, "damaged lines must be left out, the rest read");
    for (size_t i = 0; i < 200; ++i) dx::recordLauncherUse(loaded, L"app" + std::to_wstring(i), 1000 + i);
    require(loaded.size() == dx::launcherUsageLimit && dx::latestTargets(loaded).front() == L"app199",
        "the list is bounded and forgets the oldest");
    require(dx::loadLauncherUsage({}).empty() && !dx::saveLauncherUsage({}, loaded), "no folder, no file");
    require(dx::loadLauncherUsage(directory / "none").empty(), "a missing file is an empty list");

    using dx::LauncherUsageFile;
    auto state = LauncherUsageFile::damaged;
    require(dx::loadLauncherUsage(directory / "none", &state).empty() && state == LauncherUsageFile::read,
        "a missing file may be written");
    const auto file = directory / dx::launcherUsageFile;
    {
        // As a backup or a virus scanner holds it.
        const auto held = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(held != INVALID_HANDLE_VALUE, "could not hold the usage list");
        const auto refused = dx::loadLauncherUsage(directory, &state);
        CloseHandle(held);
        require(refused.empty() && state == LauncherUsageFile::unread, "a held file is told apart from a missing one");
    }
    require(dx::loadLauncherUsage(directory, &state).size() == 4 && state == LauncherUsageFile::read,
        "the list is there once the file is let go");
    { std::ofstream(file, std::ios::binary) << "not a record\n"; }
    require(dx::loadLauncherUsage(directory, &state).empty() && state == LauncherUsageFile::damaged, "no line is a record");
    require(dx::saveLauncherUsage(directory, uses, true), "could not save over the damaged list");
    auto old = file;
    old += L".bak";
    std::string before;
    std::getline(std::ifstream(old, std::ios::binary), before);
    require(before == "not a record" && dx::loadLauncherUsage(directory, &state).size() == 3 && state == LauncherUsageFile::read,
        "a damaged list is kept beside the new one");
}

void checkWriteLoss(const dx::fs::path& directory) {
    dx::fs::remove_all(directory); // Leftovers from an earlier run would satisfy the checks.
    checkTempCollision(directory / "collision");
    checkPartialReplace(directory / "replace");
    checkRefusedMerge(directory / "refused-merge");
    checkMissingSettings(directory / "settings");
    checkHeldSettings(directory / "held");
    checkNewerSettings(directory / "newer");
    checkHistory(directory / "history");
    checkHistoryWriter(directory / "writer");
    checkHistoryWait(directory / "wait");
    checkHistoryLeft(directory / "left");
    checkHistoryLoadOverlap(directory / "overlap");
    checkHistoryTurnedOnLate(directory / "late");
}

}

int wmain(int argc, wchar_t** argv) {
    const bool profiles = argc == 3 && std::wstring_view(argv[2]) == L"--profiles";
    const bool rotation = argc == 3 && std::wstring_view(argv[2]) == L"--log";
    if (argc != 2 && !profiles && !rotation) {
        std::fputs("Usage: ConfigScenario <test-output-directory> [--profiles|--log]\n", stderr);
        return 2;
    }
    try {
        winrt::init_apartment();
        if (profiles) checkProfiles(argv[1]);
        else if (rotation) checkLogRotation(argv[1]);
        else {
            // A regression that ignores the test paths must not reach the user's own settings or log.
            dx::setDataProfile(dx::DataProfile::development);
            checkConfig(argv[1]);
            checkHistoryRemoval();
            checkWriteLoss(dx::fs::path(argv[1]) / "write-loss");
            checkStoredValues(argv[1]);
            checkSafeModeSave(argv[1]);
            checkEffects();
        }
        winrt::uninit_apartment();
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "ConfigScenario: WinRT error 0x%08lX\n",
            static_cast<unsigned long>(error.code().value));
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ConfigScenario: %s\n", error.what());
        return 1;
    }
    return 0;
}
