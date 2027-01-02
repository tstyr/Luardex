#include "services/config.h"
#include "core/storage.h"
#include "services/wallpaper_library.h"
#include <cmath>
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
constexpr double settingsSchema = 1; // The schemaVersion this version writes. 0 is a file from before there was one.
static_assert(lookLimits::faceMost == LF_FACESIZE - 1, "a face name fits a LOGFONT");
bool holds(const JsonObject& json, const wchar_t* key, JsonValueType type) {
    return json.HasKey(key) && json.GetNamedValue(key).ValueType() == type;
}
// whole becomes false when something in the list is not text and is left out.
std::vector<std::wstring> readStrings(const JsonObject& json, const wchar_t* key, size_t max, bool& whole) {
    std::vector<std::wstring> result;
    for (auto value : json.GetNamedArray(key)) {
        if (value.ValueType() != JsonValueType::String) { whole = false; continue; }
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
// The stack a widget is in. Only what is not the default is written, so that the entries of the others stay as they were.
// Which of a stack is in front is told when they are shown: it may be one that cannot be then.
template<class Placement>
void readStack(const JsonObject& entry, Placement& placed) {
    placed.stackId = shortText(entry, L"stackId", 32);
    if (placed.stackId.empty()) return;
    placed.stackOrder = numberOr(entry, L"stackOrder", 0, 0, widgetStackOrderMost);
    placed.stackActive = !holds(entry, L"stackActive", JsonValueType::Boolean) || entry.GetNamedBoolean(L"stackActive");
}
template<class Placement>
void writeStack(JsonObject& entry, const Placement& placed) {
    if (placed.stackId.empty()) return;
    entry.SetNamedValue(L"stackId", JsonValue::CreateStringValue(placed.stackId));
    if (placed.stackOrder) entry.SetNamedValue(L"stackOrder", JsonValue::CreateNumberValue(placed.stackOrder));
    if (!placed.stackActive) entry.SetNamedValue(L"stackActive", JsonValue::CreateBooleanValue(false));
}
// An entry that cannot be used is left out rather than making the whole file unreadable.
std::vector<PluginWidgetPlacement> readPlacements(const JsonObject& json, bool& whole) {
    std::vector<PluginWidgetPlacement> result;
    if (!json.HasKey(L"pluginWidgets")) return result;
    for (const auto& value : json.GetNamedArray(L"pluginWidgets")) {
        if (result.size() == pluginPlacementLimit) break;
        if (value.ValueType() != JsonValueType::Object) { whole = false; continue; }
        const auto entry = value.GetObject();
        PluginWidgetPlacement placed;
        placed.plugin = shortText(entry, L"plugin", 64);
        placed.widget = shortText(entry, L"widget", 32);
        if (placed.plugin.empty() || placed.widget.empty()) { whole = false; continue; }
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
        placed.style = shortText(entry, L"style", 32);
        readStack(entry, placed);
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
        if (!placed.style.empty()) text(L"style", placed.style);
        writeStack(entry, placed);
        JsonObject settings;
        if (!placed.settings.empty() && JsonObject::TryParse(placed.settings, settings))
            entry.SetNamedValue(L"settings", settings);
        result.Append(entry);
    }
    return result;
}
// The keys that the versions with one widget of each kind have: whether it is on, and what those of its look begin with.
std::wstring widgetKey(size_t kind) { return std::wstring(builtInWidgetNames[kind]) + L"Widget"; }
// As readPlacements(). An entry of a kind that this version does not know is left out.
std::vector<WidgetPlacement> readWidgets(const JsonObject& json, bool& whole) {
    std::vector<WidgetPlacement> result;
    for (const auto& value : json.GetNamedArray(L"widgets")) {
        if (result.size() == builtInPlacementLimit) { whole = false; break; }
        if (value.ValueType() != JsonValueType::Object) { whole = false; continue; }
        const auto entry = value.GetObject();
        const auto kind = std::find(builtInWidgetNames.begin(), builtInWidgetNames.end(), shortText(entry, L"kind", 32));
        if (kind == builtInWidgetNames.end()) { whole = false; continue; }
        const auto flag = [&](const wchar_t* key, bool otherwise) {
            return holds(entry, key, JsonValueType::Boolean) ? entry.GetNamedBoolean(key) : otherwise;
        };
        WidgetPlacement placed;
        placed.kind = static_cast<BuiltInWidget>(kind - builtInWidgetNames.begin());
        placed.id = shortText(entry, L"id", 32);
        // One that was copied by hand becomes a widget of its own.
        if (placed.id.empty() || std::any_of(result.begin(), result.end(), [&](const auto& other) { return other.id == placed.id; }))
            placed.id = newWidgetId(result, placed.kind);
        placed.shown = flag(L"shown", false);
        if (const auto style = shortText(entry, L"style", 32); !style.empty()) placed.style = style;
        if (const auto size = shortText(entry, L"size", 32); !size.empty()) placed.size = size;
        placed.opacity = numberOr(entry, L"opacity", 94, 35, 100);
        placed.automatic = flag(L"automatic", true);
        placed.corner = numberOr(entry, L"corner", widgetCornerRight, 0, 3);
        placed.monitor = shortText(entry, L"monitor", 512);
        placed.x = numberOr(entry, L"x", 0, -32000, 32000);
        placed.y = numberOr(entry, L"y", 0, -32000, 32000);
        placed.mediaLeftAlign = flag(L"mediaLeftAlign", false);
        placed.mediaShowAlbum = flag(L"mediaShowAlbum", false);
        placed.mediaCover = flag(L"mediaCover", false);
        // Migrate legacy media style="cover" into the independent mediaCover design flag.
        if (placed.kind == BuiltInWidget::media && placed.style == L"cover") {
            placed.mediaCover = true;
            placed.style = widgetStyleNames[0];
        }
        readStack(entry, placed);
        result.push_back(std::move(placed));
    }
    return result;
}
JsonArray widgetList(const std::vector<WidgetPlacement>& input) {
    JsonArray result;
    for (const auto& placed : input) {
        JsonObject entry;
        const auto text = [&](const wchar_t* key, std::wstring_view value) {
            entry.SetNamedValue(key, JsonValue::CreateStringValue(value));
        };
        const auto number = [&](const wchar_t* key, int value) { entry.SetNamedValue(key, JsonValue::CreateNumberValue(value)); };
        const auto flag = [&](const wchar_t* key, bool value) { entry.SetNamedValue(key, JsonValue::CreateBooleanValue(value)); };
        text(L"id", placed.id); text(L"kind", builtInWidgetNames[static_cast<size_t>(placed.kind)]);
        flag(L"shown", placed.shown); text(L"style", placed.style); text(L"size", placed.size); number(L"opacity", placed.opacity);
        flag(L"automatic", placed.automatic); number(L"corner", placed.corner);
        text(L"monitor", placed.monitor); number(L"x", placed.x); number(L"y", placed.y);
        if (placed.mediaLeftAlign) flag(L"mediaLeftAlign", true);
        if (placed.mediaShowAlbum) flag(L"mediaShowAlbum", true);
        if (placed.mediaCover) flag(L"mediaCover", true);
        writeStack(entry, placed);
        result.Append(entry);
    }
    return result;
}
// Where one widget stands, of a display set or a scene. Nothing when it has no id.
std::optional<TopologyWidget> readPlace(const JsonObject& from) {
    const auto flag = [&](const wchar_t* key, bool otherwise) {
        return holds(from, key, JsonValueType::Boolean) ? from.GetNamedBoolean(key) : otherwise;
    };
    TopologyWidget widget;
    widget.id = shortText(from, L"id", 100);
    if (widget.id.empty()) return std::nullopt;
    widget.monitor = shortText(from, L"monitor", 512);
    widget.x = numberOr(from, L"x", 0, -32000, 32000);
    widget.y = numberOr(from, L"y", 0, -32000, 32000);
    // 0 for a built-in one. Otherwise within what readPlacements() allows.
    widget.width = numberOr(from, L"width", 0, 0, 480);
    widget.height = numberOr(from, L"height", 0, 0, 480);
    if (widget.width < 120 || widget.height < 48) widget.width = widget.height = 0;
    widget.visible = flag(L"visible", true);
    widget.automatic = flag(L"automatic", false);
    widget.corner = numberOr(from, L"corner", 0, 0, 3);
    readStack(from, widget);
    return widget;
}
JsonObject place(const TopologyWidget& widget) {
    JsonObject to;
    const auto number = [&](const wchar_t* key, int value) { to.SetNamedValue(key, JsonValue::CreateNumberValue(value)); };
    to.SetNamedValue(L"id", JsonValue::CreateStringValue(widget.id));
    to.SetNamedValue(L"monitor", JsonValue::CreateStringValue(widget.monitor));
    number(L"x", widget.x); number(L"y", widget.y); number(L"width", widget.width); number(L"height", widget.height);
    to.SetNamedValue(L"visible", JsonValue::CreateBooleanValue(widget.visible));
    to.SetNamedValue(L"automatic", JsonValue::CreateBooleanValue(widget.automatic));
    number(L"corner", widget.corner);
    writeStack(to, widget);
    return to;
}
// As readPlacements(). One without a usable key is left out.
std::vector<TopologyProfile> readTopologies(const JsonObject& json, bool& whole) {
    std::vector<TopologyProfile> result;
    for (const auto& value : json.GetNamedArray(L"topologyProfiles")) {
        if (result.size() == topologyProfileLimit) break;
        if (value.ValueType() != JsonValueType::Object) { whole = false; continue; }
        const auto entry = value.GetObject();
        const auto flag = [](const JsonObject& from, const wchar_t* key, bool otherwise) {
            return holds(from, key, JsonValueType::Boolean) ? from.GetNamedBoolean(key) : otherwise;
        };
        TopologyProfile kept;
        kept.key = shortText(entry, L"key", topologyKeyLength);
        if (!topologyKeyValid(kept.key)) { whole = false; continue; }
        if (std::any_of(result.begin(), result.end(), [&](const auto& other) { return other.key == kept.key; })) continue;
        kept.shellDisplay = shortText(entry, L"shellDisplay", 512);
        kept.dockAlways = flag(entry, L"dockAlways", false);
        kept.dockWorkArea = flag(entry, L"dockWorkArea", false);
        if (holds(entry, L"widgets", JsonValueType::Array)) for (const auto& item : entry.GetNamedArray(L"widgets")) {
            if (kept.widgets.size() == topologyWidgetLimit) break;
            if (item.ValueType() != JsonValueType::Object) { whole = false; continue; }
            auto widget = readPlace(item.GetObject());
            if (!widget) { whole = false; continue; }
            kept.widgets.push_back(std::move(*widget));
        }
        result.push_back(std::move(kept));
    }
    return result;
}
JsonArray topologies(const std::vector<TopologyProfile>& input) {
    JsonArray result;
    for (const auto& kept : input) {
        JsonArray widgets;
        for (const auto& widget : kept.widgets) widgets.Append(place(widget));
        JsonObject entry;
        entry.SetNamedValue(L"key", JsonValue::CreateStringValue(kept.key));
        entry.SetNamedValue(L"shellDisplay", JsonValue::CreateStringValue(kept.shellDisplay));
        entry.SetNamedValue(L"dockAlways", JsonValue::CreateBooleanValue(kept.dockAlways));
        entry.SetNamedValue(L"dockWorkArea", JsonValue::CreateBooleanValue(kept.dockWorkArea));
        entry.SetNamedValue(L"widgets", widgets);
        result.Append(entry);
    }
    return result;
}
// One without a name is left out: nothing could be said of it.
std::vector<OwnScene> readOwnScenes(const JsonObject& json, bool& whole) {
    std::vector<OwnScene> result;
    for (const auto& value : json.GetNamedArray(L"ownScenes")) {
        if (result.size() == ownSceneMost) { whole = false; break; }
        if (value.ValueType() != JsonValueType::Object) { whole = false; continue; }
        const auto entry = value.GetObject();
        const auto flag = [&](const wchar_t* key) { return holds(entry, key, JsonValueType::Boolean) && entry.GetNamedBoolean(key); };
        OwnScene scene;
        scene.name = ownSceneName(shortText(entry, L"name", 256));
        if (scene.name.empty()) { whole = false; continue; }
        scene.at = numberOr(entry, L"at", -1, -1, 24 * 60 - 1);
        scene.light = flag(L"light");
        scene.systemTheme = flag(L"systemTheme");
        scene.wallAccent = flag(L"wallAccent");
        scene.tint = numberOr(entry, L"tint", 0, 0, lookLimits::tintMost);
        scene.wallpaper = shortText(entry, L"wallpaper", 32767);
        scene.dockAlways = flag(L"dockAlways");
        if (holds(entry, L"pins", JsonValueType::Array)) for (const auto& item : entry.GetNamedArray(L"pins")) {
            if (scene.pins.size() == 24) break;
            if (item.ValueType() != JsonValueType::String) { whole = false; continue; }
            scene.pins.push_back(std::wstring(item.GetString()));
        }
        if (holds(entry, L"widgets", JsonValueType::Array)) scene.widgets = readWidgets(entry, whole);
        if (holds(entry, L"pluginWidgets", JsonValueType::Array)) for (const auto& item : entry.GetNamedArray(L"pluginWidgets")) {
            if (scene.pluginWidgets.size() == topologyWidgetLimit) break;
            auto widget = item.ValueType() == JsonValueType::Object ? readPlace(item.GetObject()) : std::nullopt;
            if (!widget) { whole = false; continue; }
            scene.pluginWidgets.push_back(std::move(*widget));
        }
        result.push_back(std::move(scene));
    }
    return result;
}
JsonArray ownSceneList(const std::vector<OwnScene>& input) {
    JsonArray result;
    for (const auto& scene : input) {
        JsonObject entry;
        const auto text = [&](const wchar_t* key, const std::wstring& value) { entry.SetNamedValue(key, JsonValue::CreateStringValue(value)); };
        const auto flag = [&](const wchar_t* key, bool value) { entry.SetNamedValue(key, JsonValue::CreateBooleanValue(value)); };
        text(L"name", scene.name);
        entry.SetNamedValue(L"at", JsonValue::CreateNumberValue(scene.at));
        flag(L"light", scene.light); flag(L"systemTheme", scene.systemTheme); flag(L"wallAccent", scene.wallAccent);
        entry.SetNamedValue(L"tint", JsonValue::CreateNumberValue(scene.tint));
        text(L"wallpaper", scene.wallpaper);
        flag(L"dockAlways", scene.dockAlways);
        entry.SetNamedValue(L"pins", strings(scene.pins));
        entry.SetNamedValue(L"widgets", widgetList(scene.widgets));
        JsonArray places;
        for (const auto& widget : scene.pluginWidgets) places.Append(place(widget));
        entry.SetNamedValue(L"pluginWidgets", places);
        result.Append(entry);
    }
    return result;
}
Config interpret(const JsonObject& json) {
    const auto version = json.GetNamedNumber(L"schemaVersion", 0);
    if (version != 0 && version != settingsSchema) throw hresult_invalid_argument();
    Config c;
    // A value of another kind, from a newer version or an edit by hand, leaves that one setting at its default.
    // Refusing the whole file for it would take every other setting along.
    const auto usable = [&](const wchar_t* key, JsonValueType type) {
        if (!json.HasKey(key) || holds(json, key, type)) return json.HasKey(key);
        c.ignored.emplace_back(key);
        return false;
    };
    const auto flag = [&](const wchar_t* key, bool& setting) {
        if (usable(key, JsonValueType::Boolean)) setting = json.GetNamedBoolean(key);
    };
    const auto number = [&](const wchar_t* key, int& setting, double low, double high) {
        if (usable(key, JsonValueType::Number)) setting = static_cast<int>(std::clamp(json.GetNamedNumber(key), low, high));
    };
    const auto text = [&](const wchar_t* key, std::wstring& setting) {
        if (usable(key, JsonValueType::String)) setting = json.GetNamedString(key);
    };
    const auto list = [&](const wchar_t* key, std::vector<std::wstring>& setting, size_t most) {
        if (!usable(key, JsonValueType::Array)) return;
        bool whole = true;
        setting = readStrings(json, key, most, whole);
        if (!whole) c.ignored.emplace_back(key);
    };
    // What cannot be read must not take the taskbar or a part of the screen, as in loadFrom().
    const auto cautious = [&](const wchar_t* key, bool& setting) {
        flag(key, setting);
        if (json.HasKey(key) && !holds(json, key, JsonValueType::Boolean)) setting = false;
    };
    flag(L"persistNotices", c.persistNotices);
    flag(L"notificationAccess", c.notificationAccess);
    flag(L"glass", c.glass);
    flag(L"light", c.light);
    flag(L"systemTheme", c.systemTheme);
    c.shellDisplay=shortText(json,L"shellDisplay",512);
    flag(L"autoTopologyRestore", c.autoTopologyRestore);
    if (usable(L"topologyProfiles", JsonValueType::Array)) {
        bool whole = true;
        c.topologyProfiles = readTopologies(json, whole);
        if (!whole) c.ignored.emplace_back(L"topologyProfiles");
    }
    if (usable(L"ownScenes", JsonValueType::Array)) {
        bool whole = true;
        c.ownScenes = readOwnScenes(json, whole);
        if (!whole) c.ignored.emplace_back(L"ownScenes");
    }
    flag(L"englishInterface", c.englishInterface);
    flag(L"wallAccent", c.wallAccent);
    flag(L"ambientMedia", c.ambientMedia);
    flag(L"dockAlways", c.dockAlways);
    flag(L"dockWorkArea", c.dockWorkArea);
    flag(L"dockIndicator", c.dockIndicator);
    cautious(L"hideTaskbar", c.hideTaskbar);
    flag(L"powerSaver", c.saver);
    cautious(L"reserveTop", c.reserveTop);
    flag(L"reduceMotion", c.reduceMotion);
    flag(L"remoteMotion", c.remoteMotion);
    flag(L"weatherBar", c.weatherBar);
    // Before each widget had its own, one set of these served all three. It is what a widget without values starts
    // from; a version that knows only this set finds the clock's place and background there (serialize()). The
    // opacity is still that of the widgets of plugins.
    bool sharedClear{};
    int sharedCorner{widgetCornerRight};
    flag(L"widgetTransparent", sharedClear);
    number(L"widgetCorner", sharedCorner, 0, 3);
    number(L"widgetOpacity", c.widgetOpacity, lookLimits::widgetOpacityLeast, 100);
    // A version that knows no list saves none, so these keys are then what the user last chose.
    auto listed = std::vector<WidgetPlacement>{};
    if (usable(L"widgets", JsonValueType::Array)) {
        bool whole = true;
        listed = readWidgets(json, whole);
        if (!whole) c.ignored.emplace_back(L"widgets");
    }
    for (size_t kind = 0; kind < builtInWidgetCount; ++kind) {
        const auto name = widgetKey(kind);
        auto& placed = c.widget(static_cast<BuiltInWidget>(kind));
        bool clear = sharedClear;
        placed.corner = sharedCorner;
        placed.opacity = c.widgetOpacity;
        flag(name.c_str(), placed.shown);
        flag((name + L"Transparent").c_str(), clear);
        number((name + L"Corner").c_str(), placed.corner, 0, 3);
        number((name + L"Opacity").c_str(), placed.opacity, 35, 100);
        placed.clear(clear);
        if (std::any_of(listed.begin(), listed.end(), [&](const auto& each) { return each.kind == placed.kind; })) continue;
        placed.id = newWidgetId(listed, placed.kind);
        listed.push_back(placed);
    }
    c.widgets = std::move(listed);
    number(L"layoutMode", c.layoutMode, 0, static_cast<int>(layoutNames.size()-1));
    flag(L"autoScene", c.autoScene);
    for(size_t i=0;i<c.layoutApps.size();++i)
        c.layoutApps[i]=shortText(json,(L"layoutApp"+std::to_wstring(i)).c_str(),260);
    number(L"uiScale", c.uiScale, lookLimits::scaleLeast, lookLimits::scaleMost);
    number(L"corner", c.corner, lookLimits::cornerLeast, lookLimits::cornerMost);
    number(L"spacing", c.spacing, lookLimits::spacingLeast, lookLimits::spacingMost);
    number(L"tint", c.tint, 0, lookLimits::tintMost);
    number(L"surfaceOpacity", c.surfaceOpacity, lookLimits::opacityLeast, 100);
    text(L"face", c.face);
    c.face.resize(std::min(c.face.size(), lookLimits::faceMost));
    flag(L"showMetrics", c.showMetrics);
    flag(L"showMedia", c.showMedia);
    flag(L"showNotifications", c.showNotifications);
    flag(L"hideNoticeText", c.hideNoticeText);
    list(L"quietNotices", c.quietNotices, quietNoticeLimit);
    flag(L"showAdditionalClocks", c.showAdditionalClocks);
    flag(L"showTrayApps", c.showTrayApps);
    flag(L"widgetSaver", c.widgetSaver);
    flag(L"widgetPause", c.widgetPause);
    flag(L"widgetKey", c.widgetKey);
    flag(L"welcomeBack", c.welcomeBack);
    text(L"pauseExecutable", c.game);
    text(L"continueExecutable", c.keepPlaying);
    text(L"video", c.video);
    text(L"image", c.image);
    text(L"city", c.city);
    list(L"gallery", c.gallery, 80);
    list(L"favorites", c.favorites, 80);
    if (json.HasKey(L"wallpaperHistory")) list(L"wallpaperHistory", c.wallpaperHistory, wallpaperHistoryMost);
    else c.wallpaperHistory.assign(c.gallery.begin(), c.gallery.begin() + std::min<size_t>(c.gallery.size(), 12)); // Earlier versions kept both in one list.
    for (auto* each : {&c.gallery, &c.favorites, &c.wallpaperHistory}) dropRepeats(*each);
    list(L"pins", c.pins, 24);
    flag(L"launcherList", c.launcherList);
    flag(L"launcherRecent", c.launcherRecent);
    flag(L"launcherMotion", c.launcherMotion);
    flag(L"launcherSmooth", c.launcherSmooth);
    flag(L"launcherPinned", c.launcherPinned);
    flag(L"launcherFrequent", c.launcherFrequent);
    flag(L"launcherAll", c.launcherAll);
    number(L"launcherCollapsed", c.launcherCollapsed, 0, 15);
    number(L"launcherIcon", c.launcherIcon, 28, 54);
    number(L"launcherWidth", c.launcherWidth, 460, 1300);
    number(L"launcherHeight", c.launcherHeight, 365, 900);
    number(L"launcherSpeed", c.launcherSpeed, 60, 160);
    number(L"launcherDensity", c.launcherDensity, 0, 2);
    number(L"launcherOrder", c.launcherOrder, 0, 3);
    number(L"launcherPosition", c.launcherPosition, 0, 2);
    number(L"launcherStyle", c.launcherStyle, 0, 1);
    list(L"launcherFavorites", c.launcherFavorites, 128);
    list(L"enabledPlugins", c.plugins, 32);
    if (usable(L"pluginWidgets", JsonValueType::Array)) {
        bool whole = true;
        c.pluginWidgets = readPlacements(json, whole);
        if (!whole) c.ignored.emplace_back(L"pluginWidgets");
    }
    // What cannot be read here must not let the information flow again: the plugins are then left off, and the user
    // sees what each is given when turning it on.
    list(L"stoppedPluginPermissions", c.pluginStops, pluginStopLimit);
    if (json.HasKey(L"stoppedPluginPermissions") &&
        (!holds(json, L"stoppedPluginPermissions", JsonValueType::Array) ||
            json.GetNamedArray(L"stoppedPluginPermissions").Size() != c.pluginStops.size())) {
        c.plugins.clear();
        // Also named when only the number of entries is wrong, so that it is told and the file is kept.
        if (std::find(c.ignored.begin(), c.ignored.end(), L"stoppedPluginPermissions") == c.ignored.end())
            c.ignored.emplace_back(L"stoppedPluginPermissions");
    }
    flag(L"debugMenu", c.debugMenu);
    if (usable(L"modules", JsonValueType::Array)) {
        c.modules.clear();
        bool whole = true;
        for (auto value : json.GetNamedArray(L"modules")) {
            if (value.ValueType() != JsonValueType::Number) { whole = false; continue; }
            double num = value.GetNumber();
            if (num < 1 || num > 9 || num == retiredWallpaperModule || std::floor(num) != num) continue;
            int item = static_cast<int>(num);
            if (std::find(c.modules.begin(), c.modules.end(), item) == c.modules.end()) c.modules.push_back(item);
        }
        if (!whole) c.ignored.emplace_back(L"modules");
    }
    return c;
}
std::string serialize(const Config& c) {
    JsonObject json;
    auto flag = [&](const wchar_t* key, bool setting) { json.SetNamedValue(key, JsonValue::CreateBooleanValue(setting)); };
    auto text = [&](const wchar_t* key, const std::wstring& setting) { json.SetNamedValue(key, JsonValue::CreateStringValue(setting)); };
    json.SetNamedValue(L"schemaVersion", JsonValue::CreateNumberValue(settingsSchema));
    flag(L"notificationAccess", c.notificationAccess);flag(L"persistNotices", c.persistNotices);
    flag(L"glass", c.glass); flag(L"light", c.light);flag(L"wallAccent",c.wallAccent); flag(L"dockAlways", c.dockAlways);
    flag(L"ambientMedia", c.ambientMedia);
    flag(L"dockWorkArea", c.dockWorkArea);
    flag(L"dockIndicator", c.dockIndicator);
    flag(L"systemTheme", c.systemTheme);
    text(L"shellDisplay",c.shellDisplay);
    flag(L"autoTopologyRestore", c.autoTopologyRestore);
    json.SetNamedValue(L"topologyProfiles", topologies(c.topologyProfiles));
    json.SetNamedValue(L"ownScenes", ownSceneList(c.ownScenes));
    flag(L"englishInterface", c.englishInterface);
    flag(L"hideTaskbar", c.hideTaskbar); flag(L"powerSaver", c.saver); flag(L"reserveTop", c.reserveTop);
    flag(L"weatherBar", c.weatherBar);
    json.SetNamedValue(L"widgets", widgetList(c.widgets));
    const auto look = [&](const std::wstring& name, const WidgetPlacement& value, int opacity) {
        flag((name + L"Transparent").c_str(), value.transparent());
        json.SetNamedValue(name + L"Corner", JsonValue::CreateNumberValue(value.corner));
        json.SetNamedValue(name + L"Opacity", JsonValue::CreateNumberValue(opacity));
    };
    // For the versions that have one widget of each kind, and those that have one look for all: the first of each.
    auto widgets = c.widgets;
    for (size_t kind = 0; kind < builtInWidgetCount; ++kind) {
        const auto& first = firstWidget(widgets, static_cast<BuiltInWidget>(kind));
        if (!kind) look(L"widget", first, c.widgetOpacity);
        flag(widgetKey(kind).c_str(), first.shown);
        look(widgetKey(kind), first, first.opacity);
    }
    json.SetNamedValue(L"uiScale",JsonValue::CreateNumberValue(c.uiScale));
    json.SetNamedValue(L"corner",JsonValue::CreateNumberValue(c.corner));
    json.SetNamedValue(L"spacing",JsonValue::CreateNumberValue(c.spacing));
    json.SetNamedValue(L"surfaceOpacity",JsonValue::CreateNumberValue(c.surfaceOpacity));
    json.SetNamedValue(L"tint",JsonValue::CreateNumberValue(c.tint));
    text(L"face",c.face);
    flag(L"reduceMotion", c.reduceMotion); flag(L"remoteMotion", c.remoteMotion);
    flag(L"showMetrics", c.showMetrics); flag(L"showMedia", c.showMedia);
    flag(L"showNotifications", c.showNotifications); flag(L"hideNoticeText", c.hideNoticeText);
    json.SetNamedValue(L"quietNotices", strings(c.quietNotices));
    flag(L"showAdditionalClocks", c.showAdditionalClocks); flag(L"showTrayApps", c.showTrayApps);
    flag(L"widgetSaver", c.widgetSaver); flag(L"widgetPause", c.widgetPause); flag(L"widgetKey", c.widgetKey);
    flag(L"welcomeBack", c.welcomeBack);
    json.SetNamedValue(L"layoutMode",JsonValue::CreateNumberValue(c.layoutMode));
    flag(L"autoScene", c.autoScene);
    for(size_t i=0;i<c.layoutApps.size();++i)text((L"layoutApp"+std::to_wstring(i)).c_str(),c.layoutApps[i]);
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
    json.SetNamedValue(L"stoppedPluginPermissions", strings(c.pluginStops));
    flag(L"debugMenu", c.debugMenu);
    return to_string(json.Stringify()) + "\n";
}
// A file of another program may use the same name for something else, so the kind counts as well.
bool hasSettingsKey(const JsonObject& json) {
    const auto known = JsonObject::Parse(to_hstring(serialize(Config{})));
    for (const auto& member : json)
        if (holds(known, member.Key().c_str(), member.Value().ValueType())) return true;
    return false;
}
// Preserve the unreadable file without replacing the valid backup. stay: as a copy, and the file remains.
bool moveAside(const fs::path& path, bool stay = false) {
    // Another one may have the same name: from a moment ago, or from an earlier start of Windows.
    const auto now = ticks();
    for (auto stamp = now; stamp < now + 100; ++stamp) {
        auto damaged = path; damaged += L".invalid-" + std::to_wstring(stamp);
        if (stay ? CopyFileW(path.c_str(), damaged.c_str(), TRUE) :
            MoveFileExW(path.c_str(), damaged.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
        const auto error = GetLastError();
        if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) return false;
    }
    return false;
}
}
std::vector<std::wstring> defaultPins() {
    wchar_t windows[MAX_PATH]{};
    if (!GetWindowsDirectoryW(windows, MAX_PATH)) return {};
    return {(fs::path(windows) / L"explorer.exe").wstring(), (fs::path(windows) / L"system32" / L"notepad.exe").wstring()};
}
bool Config::exportLayout(const fs::path& path) const {
    JsonObject json;
    json.SetNamedValue(L"layoutVersion",JsonValue::CreateNumberValue(1));
    json.SetNamedValue(L"mode",JsonValue::CreateNumberValue(layoutMode));
    return atomicWrite(path,to_string(json.Stringify()),false);
}

std::optional<int> Config::importLayout(const fs::path& path) try {
    std::ifstream file(path,std::ios::binary);
    char bytes[1024];
    file.read(bytes,sizeof(bytes));
    if(!file.eof()||file.bad()||!file.gcount())return std::nullopt;
    std::string_view data(bytes,static_cast<size_t>(file.gcount()));
    if(data.starts_with("\xEF\xBB\xBF"))data.remove_prefix(3);
    const auto json=JsonObject::Parse(to_hstring(data));
    if(json.GetNamedNumber(L"layoutVersion")!=1)return std::nullopt;
    const auto mode=json.GetNamedNumber(L"mode");
    for(int i=0;i<static_cast<int>(layoutNames.size());++i)if(mode==i)return i;
    return std::nullopt;
} catch(const hresult_error&) { return std::nullopt; }

namespace {
// held: the file is there, but another program keeps it from being read. It says nothing about the content.
// newer: whole, but of a later version, whose settings this one does not know.
enum class Loaded { yes, held, newer, unusable };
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
        if (holds(json, L"schemaVersion", JsonValueType::Number)) {
            const auto version = json.GetNamedNumber(L"schemaVersion");
            if (version > settingsSchema && version == std::floor(version)) return Loaded::newer;
        }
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
void Config::logIgnored() const {
    std::wstring names;
    for (const auto& key : ignored) names += (names.empty() ? L"" : L", ") + key;
    if (!names.empty()) log(L"Settings of an unexpected kind left out: " + names);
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
    config.logIgnored();
    if (problem) *problem = found;
    return config;
}
Config Config::loadFrom(const fs::path& directory, std::wstring_view* problem, Unread* unread) {
    Config config;
    auto path = directory / L"settings.json";
    auto backup = path; backup += L".bak";
    // Both files stay as they are, for the version that wrote them. Until the user decides otherwise this run has
    // the defaults, without what would change Windows and without plugins.
    const auto leave = [&](bool keepBackup) {
        if (problem) *problem = L"Configuration of a newer version; left unchanged";
        if (unread) *unread = {false, keepBackup, true};
        Config defaults;
        defaults.hideTaskbar = false; defaults.reserveTop = false;
        return defaults;
    };
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // An interrupted replace can leave only the backup; the next save keeps it.
        if (const auto result = readPatiently(backup, config); result == Loaded::newer) {
            return leave(true);
        } else if (result == Loaded::yes) {
            if (problem) *problem = L"Configuration missing; loaded backup";
            if (unread) unread->backup = !config.ignored.empty();
        } else if (GetFileAttributesW(backup.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (problem) *problem = L"Configuration missing; backup unreadable";
            config.hideTaskbar = false; config.reserveTop = false;
            if (unread) unread->backup = result == Loaded::held;
        }
    } else if (const auto result = readPatiently(path, config); result != Loaded::yes) {
        const bool held = result == Loaded::held;
        if (result == Loaded::newer) {
            const auto spare = readPatiently(backup, config);
            return leave(spare == Loaded::newer || spare == Loaded::held || !config.ignored.empty());
        }
        if (problem) *problem = held ? L"Configuration held by another program; attempting backup" :
            L"Invalid configuration; attempting backup";
        const auto spare = readPatiently(backup, config);
        if (spare == Loaded::newer) return leave(true);
        if (spare != Loaded::yes) {
            config.hideTaskbar = false; config.reserveTop = false;
        }
        // The content of a held file is not known to be damaged, so nothing takes its place now. Nor do defaults
        // while the backup may hold the settings: the save after them would push it out.
        const bool wait = held || spare == Loaded::held;
        const bool replaced = !wait && moveAside(path) && config.exportTo(path);
        // The next start finds usable settings and would not know that the backup has more than they do.
        const bool partly = !config.ignored.empty() && !(replaced && moveAside(backup));
        if (unread) *unread = {!replaced && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES,
            spare == Loaded::held || partly};
    } else if (!config.ignored.empty()) {
        // The rest is used, but the file goes on existing as it was: two saves would push out what was left out.
        // It stays in place until the new one is written, or the next start would fall back to the backup.
        if (problem) *problem = L"Configuration partly unusable; the rest was kept";
        const bool replaced = moveAside(path, true) && config.exportTo(path, false);
        if (unread) unread->settings = !replaced;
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
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES &&
        (!importFrom(path, current) || !current.ignored.empty()) && !moveAside(path)) return false;
    return exportTo(path);
}
bool Config::save(Unread& unread) const { return !dataPath().empty() && saveTo(dataPath(), unread); }
bool Config::saveTo(const fs::path& directory, Unread& unread) const {
    if (unread.newer) return false;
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
    try {
        const auto text = serialize(*this);
        if (!atomicWrite(path, text, backup)) return false;
        if (!backup || pluginStops.empty()) return true;
        // .bak is read when the file cannot be, so it must not give back what has just been stopped. Where it
        // would, a second write puts these settings there too.
        auto spare = path; spare += L".bak";
        Config kept;
        if (!importFrom(spare, kept) || std::all_of(pluginStops.begin(), pluginStops.end(), [&](const std::wstring& stop) {
                return std::find(kept.pluginStops.begin(), kept.pluginStops.end(), stop) != kept.pluginStops.end();
            })) return true;
        return atomicWrite(path, text, true);
    } catch (...) { return false; }
}
}
