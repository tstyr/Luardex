#include "services/config.h"
#include "core/storage.h"
#include "services/wallpaper_library.h"
#include <fstream>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace dx {
using namespace winrt;
using namespace winrt::Windows::Data::Json;

namespace {
JsonArray strings(const std::vector<std::wstring>& input) {
    JsonArray result;
    for (auto& value : input) result.Append(JsonValue::CreateStringValue(value));
    return result;
}
std::vector<std::wstring> readStrings(const JsonObject& json, const wchar_t* key, size_t max) {
    std::vector<std::wstring> result;
    if (!json.HasKey(key)) return result;
    for (auto value : json.GetNamedArray(key)) {
        auto text = value.GetString();
        if (!text.empty() && text.size() < 32768) result.emplace_back(text);
        if (result.size() == max) break;
    }
    return result;
}
std::wstring shortText(const JsonObject& json, const wchar_t* key, size_t most) {
    if (!json.HasKey(key) || json.GetNamedValue(key).ValueType() != JsonValueType::String) return {};
    std::wstring text{json.GetNamedString(key)};
    return text.size() > most ? std::wstring{} : text;
}
int numberOr(const JsonObject& json, const wchar_t* key, int otherwise, int low, int high) {
    if (!json.HasKey(key) || json.GetNamedValue(key).ValueType() != JsonValueType::Number) return otherwise;
    return static_cast<int>(std::clamp(json.GetNamedNumber(key), static_cast<double>(low), static_cast<double>(high)));
}
// An entry that cannot be used is left out rather than making the whole file unreadable.
std::vector<PluginWidgetPlacement> readPlacements(const JsonObject& json) {
    std::vector<PluginWidgetPlacement> result;
    if (!json.HasKey(L"pluginWidgets")) return result;
    for (const auto& value : json.GetNamedArray(L"pluginWidgets")) {
        if (result.size() == pluginPlacementLimit) break;
        if (value.ValueType() != JsonValueType::Object) continue;
        const auto entry = value.GetObject();
        PluginWidgetPlacement placed;
        placed.plugin = shortText(entry, L"plugin", 64);
        placed.widget = shortText(entry, L"widget", 32);
        if (placed.plugin.empty() || placed.widget.empty()) continue;
        if (std::any_of(result.begin(), result.end(), [&](const PluginWidgetPlacement& other) {
                return other.plugin == placed.plugin && other.widget == placed.widget;
            })) continue;
        placed.monitor = shortText(entry, L"monitor", 512);
        placed.x = numberOr(entry, L"x", 0, -32000, 32000);
        placed.y = numberOr(entry, L"y", 0, -32000, 32000);
        placed.width = numberOr(entry, L"width", 240, 120, 480);
        placed.height = numberOr(entry, L"height", 120, 48, 480);
        placed.visible = !entry.HasKey(L"visible") || entry.GetNamedValue(L"visible").ValueType() != JsonValueType::Boolean ||
            entry.GetNamedBoolean(L"visible");
        if (entry.HasKey(L"settings") && entry.GetNamedValue(L"settings").ValueType() == JsonValueType::Object) {
            const std::wstring settings{entry.GetNamedObject(L"settings").Stringify()};
            if (settings.size() <= 4096) placed.settings = settings;
        }
        result.push_back(std::move(placed));
    }
    return result;
}
JsonArray placements(const std::vector<PluginWidgetPlacement>& input) {
    JsonArray result;
    for (const auto& placed : input) {
        JsonObject entry;
        const auto text = [&](const wchar_t* key, const std::wstring& value) {
            entry.SetNamedValue(key, JsonValue::CreateStringValue(value));
        };
        const auto number = [&](const wchar_t* key, int value) {
            entry.SetNamedValue(key, JsonValue::CreateNumberValue(value));
        };
        text(L"plugin", placed.plugin); text(L"widget", placed.widget); text(L"monitor", placed.monitor);
        number(L"x", placed.x); number(L"y", placed.y); number(L"width", placed.width); number(L"height", placed.height);
        entry.SetNamedValue(L"visible", JsonValue::CreateBooleanValue(placed.visible));
        JsonObject settings;
        if (!placed.settings.empty() && JsonObject::TryParse(placed.settings, settings))
            entry.SetNamedValue(L"settings", settings);
        result.Append(entry);
    }
    return result;
}
Config interpret(const JsonObject& json) {
    const auto version = json.GetNamedNumber(L"schemaVersion", 0);
    if (version != 0 && version != 1) throw hresult_invalid_argument();
    Config c;
    c.persistNotices = json.GetNamedBoolean(L"persistNotices", c.persistNotices);
    c.notificationAccess = json.GetNamedBoolean(L"notificationAccess", c.notificationAccess);
    c.glass = json.GetNamedBoolean(L"glass", c.glass);
    c.light = json.GetNamedBoolean(L"light", c.light);
    c.systemTheme = json.GetNamedBoolean(L"systemTheme", c.systemTheme);
    c.wallAccent=json.GetNamedBoolean(L"wallAccent",false);
    c.dockAlways = json.GetNamedBoolean(L"dockAlways", c.dockAlways);
    c.dockWorkArea = json.GetNamedBoolean(L"dockWorkArea", c.dockWorkArea);
    c.dockIndicator = json.GetNamedBoolean(L"dockIndicator", c.dockIndicator);
    c.hideTaskbar = json.GetNamedBoolean(L"hideTaskbar", c.hideTaskbar);
    c.saver = json.GetNamedBoolean(L"powerSaver", c.saver);
    c.reserveTop = json.GetNamedBoolean(L"reserveTop", c.reserveTop);
    c.reduceMotion = json.GetNamedBoolean(L"reduceMotion", c.reduceMotion);
    c.remoteMotion = json.GetNamedBoolean(L"remoteMotion", c.remoteMotion);
    c.weatherBar = json.GetNamedBoolean(L"weatherBar", c.weatherBar);
    c.clockWidget = json.GetNamedBoolean(L"clockWidget", c.clockWidget);
    c.statsWidget = json.GetNamedBoolean(L"statsWidget", c.statsWidget);
    c.weatherWidget = json.GetNamedBoolean(L"weatherWidget", c.weatherWidget);
    c.widgetTransparent = json.GetNamedBoolean(L"widgetTransparent", c.widgetTransparent);
    c.uiScale=static_cast<int>(std::clamp(json.GetNamedNumber(L"uiScale",c.uiScale),80.0,130.0));
    c.corner=static_cast<int>(std::clamp(json.GetNamedNumber(L"corner",c.corner),16.0,32.0));
    c.spacing=static_cast<int>(std::clamp(json.GetNamedNumber(L"spacing",c.spacing),6.0,16.0));
    c.tint=static_cast<int>(std::clamp(json.GetNamedNumber(L"tint",c.tint),0.0,3.0));
    c.surfaceOpacity=static_cast<int>(std::clamp(json.GetNamedNumber(L"surfaceOpacity",c.surfaceOpacity),75.0,100.0));
    c.face=std::wstring(json.GetNamedString(L"face",c.face)).substr(0,LF_FACESIZE-1);
    c.widgetCorner = static_cast<int>(std::clamp(json.GetNamedNumber(L"widgetCorner", c.widgetCorner), 0.0, 3.0));
    c.widgetOpacity = static_cast<int>(std::clamp(json.GetNamedNumber(L"widgetOpacity", c.widgetOpacity), 35.0, 100.0));
    c.showMetrics = json.GetNamedBoolean(L"showMetrics", c.showMetrics);
    c.showMedia = json.GetNamedBoolean(L"showMedia", c.showMedia);
    c.showNotifications = json.GetNamedBoolean(L"showNotifications", c.showNotifications);
    c.showAdditionalClocks = json.GetNamedBoolean(L"showAdditionalClocks", c.showAdditionalClocks);
    c.showTrayApps = json.GetNamedBoolean(L"showTrayApps", c.showTrayApps);
    c.game = json.GetNamedString(L"pauseExecutable", L"");
    c.keepPlaying = json.GetNamedString(L"continueExecutable", L"");
    c.video = json.GetNamedString(L"video", L"");
    c.image = json.GetNamedString(L"image", L"");
    c.city = json.GetNamedString(L"city", L"");
    c.gallery = readStrings(json, L"gallery", 80);
    c.favorites = readStrings(json,L"favorites",80);
    if (json.HasKey(L"wallpaperHistory")) c.wallpaperHistory = readStrings(json, L"wallpaperHistory", wallpaperHistoryMost);
    else c.wallpaperHistory.assign(c.gallery.begin(), c.gallery.begin() + std::min<size_t>(c.gallery.size(), 12)); // Earlier versions kept both in one list.
    for (auto* list : {&c.gallery, &c.favorites, &c.wallpaperHistory}) dropRepeats(*list);
    if (json.HasKey(L"pins")) c.pins = readStrings(json, L"pins", 24);
    c.launcherList=json.GetNamedBoolean(L"launcherList",c.launcherList);
    c.launcherRecent=json.GetNamedBoolean(L"launcherRecent",c.launcherRecent);
    c.launcherMotion=json.GetNamedBoolean(L"launcherMotion",c.launcherMotion);
    c.launcherSmooth=json.GetNamedBoolean(L"launcherSmooth",c.launcherSmooth);
    c.launcherPinned=json.GetNamedBoolean(L"launcherPinned",c.launcherPinned);
    c.launcherFrequent=json.GetNamedBoolean(L"launcherFrequent",c.launcherFrequent);
    c.launcherAll=json.GetNamedBoolean(L"launcherAll",c.launcherAll);
    c.launcherCollapsed=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherCollapsed",c.launcherCollapsed),0.0,15.0));
    c.launcherIcon=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherIcon",c.launcherIcon),28.0,54.0));
    c.launcherWidth=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherWidth",c.launcherWidth),460.0,1300.0));
    c.launcherHeight=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherHeight",c.launcherHeight),365.0,900.0));
    c.launcherSpeed=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherSpeed",c.launcherSpeed),60.0,160.0));
    c.launcherDensity=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherDensity",c.launcherDensity),0.0,2.0));
    c.launcherOrder=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherOrder",c.launcherOrder),0.0,3.0));
    c.launcherPosition=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherPosition",c.launcherPosition),0.0,2.0));
    c.launcherStyle=static_cast<int>(std::clamp(json.GetNamedNumber(L"launcherStyle",c.launcherStyle),0.0,1.0));
    c.launcherFavorites=readStrings(json,L"launcherFavorites",128);
    c.plugins = readStrings(json, L"enabledPlugins", 32);
    c.pluginWidgets = readPlacements(json);
    c.debugMenu = json.GetNamedBoolean(L"debugMenu", c.debugMenu);
    if (json.HasKey(L"modules")) {
        c.modules.clear();
        for (auto value : json.GetNamedArray(L"modules")) {
            double num = value.GetNumber();
            if (num < 1 || num > 9 || num == retiredWallpaperModule || std::floor(num) != num) continue;
            int item = static_cast<int>(num);
            if (std::find(c.modules.begin(), c.modules.end(), item) == c.modules.end()) c.modules.push_back(item);
        }
    }
    return c;
}
std::string serialize(const Config& c) {
    JsonObject json;
    auto flag = [&](const wchar_t* key, bool setting) { json.SetNamedValue(key, JsonValue::CreateBooleanValue(setting)); };
    auto text = [&](const wchar_t* key, const std::wstring& setting) { json.SetNamedValue(key, JsonValue::CreateStringValue(setting)); };
    json.SetNamedValue(L"schemaVersion", JsonValue::CreateNumberValue(1));
    flag(L"notificationAccess", c.notificationAccess);flag(L"persistNotices", c.persistNotices);
    flag(L"glass", c.glass); flag(L"light", c.light);flag(L"wallAccent",c.wallAccent); flag(L"dockAlways", c.dockAlways);
    flag(L"dockWorkArea", c.dockWorkArea);
    flag(L"dockIndicator", c.dockIndicator);
    flag(L"systemTheme", c.systemTheme);
    flag(L"hideTaskbar", c.hideTaskbar); flag(L"powerSaver", c.saver); flag(L"reserveTop", c.reserveTop);
    flag(L"weatherBar", c.weatherBar); flag(L"clockWidget", c.clockWidget);
    flag(L"statsWidget", c.statsWidget); flag(L"weatherWidget", c.weatherWidget);
    flag(L"widgetTransparent", c.widgetTransparent);
    json.SetNamedValue(L"uiScale",JsonValue::CreateNumberValue(c.uiScale));
    json.SetNamedValue(L"corner",JsonValue::CreateNumberValue(c.corner));
    json.SetNamedValue(L"spacing",JsonValue::CreateNumberValue(c.spacing));
    json.SetNamedValue(L"surfaceOpacity",JsonValue::CreateNumberValue(c.surfaceOpacity));
    json.SetNamedValue(L"tint",JsonValue::CreateNumberValue(c.tint));
    text(L"face",c.face);
    json.SetNamedValue(L"widgetCorner", JsonValue::CreateNumberValue(c.widgetCorner));
    json.SetNamedValue(L"widgetOpacity", JsonValue::CreateNumberValue(c.widgetOpacity));
    flag(L"reduceMotion", c.reduceMotion); flag(L"remoteMotion", c.remoteMotion);
    flag(L"showMetrics", c.showMetrics); flag(L"showMedia", c.showMedia);
    flag(L"showNotifications", c.showNotifications);
    flag(L"showAdditionalClocks", c.showAdditionalClocks); flag(L"showTrayApps", c.showTrayApps);
    text(L"pauseExecutable", c.game); text(L"continueExecutable", c.keepPlaying);
    text(L"video", c.video); text(L"image", c.image); text(L"city", c.city);
    json.SetNamedValue(L"gallery", strings(c.gallery));
    json.SetNamedValue(L"wallpaperHistory", strings(c.wallpaperHistory));
    json.SetNamedValue(L"favorites",strings(c.favorites)); json.SetNamedValue(L"pins", strings(c.pins));
    JsonArray modules;
    for (auto item : c.modules) modules.Append(JsonValue::CreateNumberValue(item));
    json.SetNamedValue(L"modules", modules);
    flag(L"launcherList",c.launcherList);flag(L"launcherRecent",c.launcherRecent);
    flag(L"launcherMotion",c.launcherMotion);flag(L"launcherSmooth",c.launcherSmooth);
    flag(L"launcherPinned",c.launcherPinned);flag(L"launcherFrequent",c.launcherFrequent);flag(L"launcherAll",c.launcherAll);
    json.SetNamedValue(L"launcherCollapsed",JsonValue::CreateNumberValue(c.launcherCollapsed));
    json.SetNamedValue(L"launcherIcon",JsonValue::CreateNumberValue(c.launcherIcon));
    json.SetNamedValue(L"launcherWidth",JsonValue::CreateNumberValue(c.launcherWidth));
    json.SetNamedValue(L"launcherHeight",JsonValue::CreateNumberValue(c.launcherHeight));
    json.SetNamedValue(L"launcherSpeed",JsonValue::CreateNumberValue(c.launcherSpeed));
    json.SetNamedValue(L"launcherDensity",JsonValue::CreateNumberValue(c.launcherDensity));
    json.SetNamedValue(L"launcherOrder",JsonValue::CreateNumberValue(c.launcherOrder));
    json.SetNamedValue(L"launcherPosition",JsonValue::CreateNumberValue(c.launcherPosition));
    json.SetNamedValue(L"launcherStyle",JsonValue::CreateNumberValue(c.launcherStyle));
    json.SetNamedValue(L"launcherFavorites",strings(c.launcherFavorites));
    json.SetNamedValue(L"enabledPlugins", strings(c.plugins));
    json.SetNamedValue(L"pluginWidgets", placements(c.pluginWidgets));
    flag(L"debugMenu", c.debugMenu);
    return to_string(json.Stringify()) + "\n";
}
bool hasSettingsKey(const JsonObject& json) {
    const auto known = JsonObject::Parse(to_hstring(serialize(Config{})));
    for (const auto& member : json)
        if (known.HasKey(member.Key())) return true;
    return false;
}
// Preserve the unreadable file without replacing the valid backup.
bool moveAside(const fs::path& path) {
    auto damaged = path; damaged += L".invalid-" + std::to_wstring(ticks());
    return MoveFileExW(path.c_str(), damaged.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
}
}
std::vector<std::wstring> defaultPins() {
    wchar_t windows[MAX_PATH]{};
    if (!GetWindowsDirectoryW(windows, MAX_PATH)) return {};
    return {(fs::path(windows) / L"explorer.exe").wstring(), (fs::path(windows) / L"system32" / L"notepad.exe").wstring()};
}
namespace {
// held: the file is there, but another program keeps it from being read. It says nothing about the content.
enum class Loaded { yes, held, unusable };
Loaded read(const fs::path& path, Config& config, bool userFile) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        return error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION ? Loaded::held : Loaded::unusable;
    }
    LARGE_INTEGER size{};
    std::string value;
    DWORD count{}, error{};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart <= 4 * 1024 * 1024;
    if (ok) {
        value.resize(static_cast<size_t>(size.QuadPart));
        ok = ReadFile(file, value.data(), static_cast<DWORD>(value.size()), &count, nullptr) != FALSE;
        if (!ok) error = GetLastError();
    }
    CloseHandle(file);
    if (error == ERROR_LOCK_VIOLATION) return Loaded::held;
    if (!ok || count != value.size()) return Loaded::unusable;
    try {
        if (value.starts_with("\xEF\xBB\xBF")) value.erase(0, 3);
        const auto json = JsonObject::Parse(to_hstring(value));
        if (userFile && !hasSettingsKey(json)) return Loaded::unusable;
        config = interpret(json);
        return Loaded::yes;
    } catch (...) { return Loaded::unusable; }
}
// A virus scanner or a backup lets go of a file within moments. The wait delays the start only in that case.
Loaded readPatiently(const fs::path& path, Config& config) {
    auto result = read(path, config, false);
    for (int i = 0; i < 20 && result == Loaded::held; ++i) {
        Sleep(50);
        result = read(path, config, false);
    }
    return result;
}
}
bool Config::importFrom(const fs::path& path, Config& config, bool userFile) {
    return read(path, config, userFile) == Loaded::yes;
}
Config Config::load(bool safe,std::wstring_view* problem,Unread* unread) {
    if (safe || dataPath().empty()) {
        Config config;
        config.hideTaskbar = false; config.reserveTop = false; config.glass = false;
        return config;
    }
    std::wstring_view found;
    auto config = loadFrom(dataPath(), &found, unread);
    if (!found.empty()) log(found);
    if (problem) *problem = found;
    return config;
}
Config Config::loadFrom(const fs::path& directory, std::wstring_view* problem, Unread* unread) {
    Config config;
    auto path = directory / L"settings.json";
    auto backup = path; backup += L".bak";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // An interrupted replace can leave only the backup; the next save keeps it.
        if (const auto result = readPatiently(backup, config); result == Loaded::yes) {
            if (problem) *problem = L"Configuration missing; loaded backup";
        } else if (GetFileAttributesW(backup.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (problem) *problem = L"Configuration missing; backup unreadable";
            config.hideTaskbar = false; config.reserveTop = false;
            if (unread) unread->backup = result == Loaded::held;
        }
    } else if (const auto result = readPatiently(path, config); result != Loaded::yes) {
        const bool held = result == Loaded::held;
        if (problem) *problem = held ? L"Configuration held by another program; attempting backup" :
            L"Invalid configuration; attempting backup";
        const auto spare = readPatiently(backup, config);
        if (spare != Loaded::yes) {
            config.hideTaskbar = false; config.reserveTop = false;
        }
        // The content of a held file is not known to be damaged, so nothing takes its place now. Nor do defaults
        // while the backup may hold the settings: the save after them would push it out.
        const bool wait = held || spare == Loaded::held;
        const bool replaced = !wait && moveAside(path) && config.exportTo(path);
        if (unread) *unread = {!replaced && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES, spare == Loaded::held};
    }
    return config;
}
Config Config::stored(const fs::path& path) {
    Config config;
    auto backup = path; backup += L".bak";
    if (!importFrom(path, config)) importFrom(backup, config);
    return config;
}
bool Config::replaceFile(const fs::path& path) const {
    if (path.parent_path().empty()) return false;
    Config current;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && !importFrom(path, current) && !moveAside(path))
        return false;
    return exportTo(path);
}
bool Config::save(Unread& unread) const { return !dataPath().empty() && saveTo(dataPath(), unread); }
bool Config::saveTo(const fs::path& directory, Unread& unread) const {
    const auto path = directory / L"settings.json";
    auto backup = path; backup += L".bak";
    // They may hold newer settings than these, and two saves would push both out.
    const auto keep = [](const fs::path& file, bool& pending) {
        if (pending && GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES && !moveAside(file)) return false;
        pending = false;
        return true;
    };
    return keep(backup, unread.backup) && keep(path, unread.settings) && exportTo(path);
}
bool Config::exportTo(const fs::path& path, bool backup) const {
    try { return atomicWrite(path, serialize(*this), backup); } catch (...) { return false; }
}
}
