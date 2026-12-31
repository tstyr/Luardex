// A theme pack carries the look and nothing of the person, and the colour of album art stays readable and
// comes to rest. Both are plain C++, so the same rules are checked here as the app runs.
#include "graphics/ambient_color.h"
#include "services/config.h"
#include "services/theme_pack.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

// Config starts with the pins of this PC, which config.cpp reads from Windows. A path, as there.
std::vector<std::wstring> dx::defaultPins() { return {L"C:\\Windows\\SECRET-default-pin.exe"}; }

namespace {
using namespace dx;
using ui::Rgb;

void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "theme pack and ambient colour: %s\n", message);
    std::exit(1);
}
bool has(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }
bool has(const std::wstring& text, std::wstring_view part) { return text.find(part) != std::wstring::npos; }

// Settings in which everything personal is marked, and the look is not the default one.
Config personal() {
    Config cfg;
    cfg.video = L"C:\\Users\\SECRET-user\\Videos\\SECRET-video.mp4";
    cfg.image = L"C:\\Users\\SECRET-user\\Pictures\\SECRET-image.png";
    cfg.city = L"SECRET-city";
    cfg.game = L"SECRET-game.exe";
    cfg.keepPlaying = L"SECRET-keep.exe";
    cfg.gallery = {L"C:\\Users\\SECRET-user\\SECRET-gallery.jpg"};
    cfg.favorites = {L"C:\\Users\\SECRET-user\\SECRET-favorite.jpg"};
    cfg.wallpaperHistory = {L"C:\\Users\\SECRET-user\\SECRET-history.jpg"};
    cfg.pins = {L"C:\\Users\\SECRET-user\\SECRET-pin.exe"};
    cfg.quietNotices = {L"SECRET-quiet-app"};
    cfg.pluginStops = {L"SECRET-plugin/media"};
    cfg.plugins = {L"SECRET-plugin"};
    cfg.pluginWidgets = {{L"SECRET-plugin", L"SECRET-widget", L"\\\\?\\DISPLAY#SECRET-monitor", 10, 20, 240, 120, true,
        L"{\"token\":\"SECRET-setting\"}"}};
    cfg.shellDisplay = L"\\\\?\\DISPLAY#SECRET-display";
    cfg.layoutApps = {L"SECRET-work.exe", L"SECRET-play.exe", L"SECRET-simple.exe"};
    cfg.launcherFavorites = {L"SECRET-launcher-favorite"};
    cfg.debugMenu = true;
    cfg.notificationAccess = cfg.persistNotices = true;
    for (auto& widget : cfg.widgets) {
        widget.monitor = L"\\\\?\\DISPLAY#SECRET-widget-monitor";
        widget.x = 1234;
        widget.y = 4321;
    }
    cfg.light = true;
    cfg.glass = false;
    cfg.wallAccent = true;
    cfg.ambientMedia = false;
    cfg.tint = 2;
    cfg.corner = 20;
    cfg.spacing = 14;
    cfg.surfaceOpacity = 85;
    cfg.uiScale = 110;
    cfg.face = L"Yu Gothic UI";
    cfg.modules = {7, 5, 1, 3};
    cfg.dockAlways = true;
    cfg.dockIndicator = false;
    cfg.widgetOpacity = 64;
    cfg.widget(BuiltInWidget::clock).dress(WidgetLook::accent);
    return cfg;
}

// Every setting there is, so that a revert is known to put back all of them.
bool same(const Config& a, const Config& b) {
    return a.notificationAccess == b.notificationAccess && a.persistNotices == b.persistNotices && a.glass == b.glass &&
        a.light == b.light && a.wallAccent == b.wallAccent && a.dockAlways == b.dockAlways && a.hideTaskbar == b.hideTaskbar &&
        a.saver == b.saver && a.reserveTop == b.reserveTop && a.weatherBar == b.weatherBar && a.ambientMedia == b.ambientMedia &&
        a.widgets == b.widgets && a.systemTheme == b.systemTheme && a.englishInterface == b.englishInterface &&
        a.dockWorkArea == b.dockWorkArea && a.dockIndicator == b.dockIndicator && a.widgetOpacity == b.widgetOpacity &&
        a.uiScale == b.uiScale && a.corner == b.corner && a.spacing == b.spacing && a.tint == b.tint &&
        a.surfaceOpacity == b.surfaceOpacity && a.face == b.face && a.shellDisplay == b.shellDisplay &&
        a.showMetrics == b.showMetrics && a.showMedia == b.showMedia && a.showNotifications == b.showNotifications &&
        a.reduceMotion == b.reduceMotion && a.hideNoticeText == b.hideNoticeText && a.quietNotices == b.quietNotices &&
        a.remoteMotion == b.remoteMotion && a.showAdditionalClocks == b.showAdditionalClocks && a.showTrayApps == b.showTrayApps &&
        a.widgetSaver == b.widgetSaver && a.widgetPause == b.widgetPause && a.layoutMode == b.layoutMode &&
        a.layoutApps == b.layoutApps && a.game == b.game && a.keepPlaying == b.keepPlaying && a.video == b.video &&
        a.image == b.image && a.city == b.city && a.pins == b.pins && a.gallery == b.gallery && a.favorites == b.favorites &&
        a.wallpaperHistory == b.wallpaperHistory && a.launcherList == b.launcherList && a.launcherRecent == b.launcherRecent &&
        a.launcherMotion == b.launcherMotion && a.launcherSmooth == b.launcherSmooth && a.launcherPinned == b.launcherPinned &&
        a.launcherFrequent == b.launcherFrequent && a.launcherAll == b.launcherAll && a.launcherCollapsed == b.launcherCollapsed &&
        a.launcherIcon == b.launcherIcon && a.launcherWidth == b.launcherWidth && a.launcherHeight == b.launcherHeight &&
        a.launcherSpeed == b.launcherSpeed && a.launcherDensity == b.launcherDensity && a.launcherOrder == b.launcherOrder &&
        a.launcherPosition == b.launcherPosition && a.launcherStyle == b.launcherStyle &&
        a.launcherFavorites == b.launcherFavorites && a.modules == b.modules && a.plugins == b.plugins &&
        a.pluginWidgets == b.pluginWidgets && a.pluginStops == b.pluginStops && a.debugMenu == b.debugMenu;
}
// What a pack must leave as it is, whatever it says.
bool samePerson(const Config& a, const Config& b) {
    auto look = a;
    look.light = b.light; look.systemTheme = b.systemTheme; look.glass = b.glass; look.wallAccent = b.wallAccent;
    look.ambientMedia = b.ambientMedia; look.dockAlways = b.dockAlways; look.dockIndicator = b.dockIndicator;
    look.tint = b.tint; look.corner = b.corner; look.spacing = b.spacing; look.surfaceOpacity = b.surfaceOpacity;
    look.uiScale = b.uiScale; look.widgetOpacity = b.widgetOpacity; look.face = b.face; look.modules = b.modules;
    if (look.widgets.size() != b.widgets.size()) return false;
    for (std::size_t i = 0; i < look.widgets.size(); ++i) look.widgets[i].style = b.widgets[i].style;
    return same(look, b);
}

// The names of the members, as serializeThemePack() writes them: one to a line.
std::vector<std::string> keys(const std::string& json) {
    std::vector<std::string> found;
    for (std::size_t at = 0; at < json.size();) {
        const auto end = std::min(json.find('\n', at), json.size());
        const auto open = json.find_first_not_of(' ', at);
        if (open < end && json[open] == '"') found.push_back(json.substr(open + 1, json.find('"', open + 1) - open - 1));
        at = end + 1;
    }
    return found;
}
std::string pack(const std::string& members, const std::string& appearance = {}) {
    return "{\"themePackVersion\":1" + members + (appearance.empty() ? "" : ",\"appearance\":{" + appearance + "}") + "}";
}
ThemePackError refusal(const std::string& json) {
    ThemePackError why{};
    require(!parseThemePack(json, &why), "a pack that is refused gives none");
    require(why != ThemePackError::none, "a refusal says why");
    return why;
}
ThemePack read(const std::string& json) {
    ThemePackError why{};
    const auto parsed = parseThemePack(json, &why);
    if (!parsed) {
        std::fprintf(stderr, "theme pack and ambient colour: refused %s\n", json.c_str());
        std::exit(1);
    }
    require(why == ThemePackError::none, "a pack that is read has no error");
    return *parsed;
}

void roundTrip() {
    const auto cfg = personal();
    const auto exported = exportThemePack(cfg, {L"夜明け Dawn", L"作者 A", L"朝の色。\"quoted\" \\ and 🌅"});
    const auto json = serializeThemePack(exported);
    const auto parsed = read(json);
    require(parsed == exported, "a pack that was written is read back as it was");
    require(serializeThemePack(parsed) == json, "and written the same way again");
    require(read("\xEF\xBB\xBF" + json) == exported, "a byte order mark in front does not matter");
    require(parsed.info.name == L"夜明け Dawn" && parsed.info.author == L"作者 A" &&
        parsed.info.description == L"朝の色。\"quoted\" \\ and 🌅", "what is said about the pack comes through");
    require(parsed.light == true && parsed.glass == false && parsed.wallAccent == true && parsed.ambientMedia == false &&
        parsed.tint == 2 && parsed.corner == 20 && parsed.spacing == 14 && parsed.surfaceOpacity == 85 &&
        parsed.uiScale == 110 && parsed.face == std::wstring(L"Yu Gothic UI") && parsed.modules == std::vector<int>{7, 5, 1, 3} &&
        parsed.dockAlways == true && parsed.dockIndicator == false && parsed.widgetOpacity == 64 &&
        parsed.widgetLook == std::wstring(L"accent"), "every setting of the look is in the pack");

    Config other;
    applyThemePack(other, parsed);
    require(other.light && !other.systemTheme && !other.glass && other.wallAccent && !other.ambientMedia && other.tint == 2 &&
        other.corner == 20 && other.spacing == 14 && other.surfaceOpacity == 85 && other.uiScale == 110 &&
        other.face == L"Yu Gothic UI" && other.modules == std::vector<int>{7, 5, 1, 3} && other.dockAlways &&
        !other.dockIndicator && other.widgetOpacity == 64, "another PC gets the look");
    for (const auto& widget : other.widgets) require(widget.look() == WidgetLook::accent, "each built-in widget takes the look");
    require(exportThemePack(other, exported.info) == exported, "and would hand on the same pack");
}

void nothingPersonal() {
    const auto cfg = personal();
    const auto json = serializeThemePack(exportThemePack(cfg, {L"Shared", L"", L""}));
    // The members are exactly those named in the format. A new one has to be added here on purpose.
    const std::vector<std::string> allowed{"themePackVersion", "name", "author", "description", "appearance", "light", "glass",
        "tint", "wallAccent", "ambientMedia", "face", "uiScale", "corner", "spacing", "surfaceOpacity", "modules", "dockAlways",
        "dockIndicator", "widgetOpacity", "widgetLook"};
    require(keys(json) == allowed, "an exported pack has the members of the format and no other");
    for (const char* marker : {"SECRET", "C:\\", "Users", "DISPLAY", ".exe", ".png", ".mp4", ".jpg", "token"})
        require(!has(json, marker), "nothing of the person or the PC is in an exported pack");
    for (const char* key : {"\"image\"", "\"video\"", "\"gallery\"", "\"favorites\"", "\"wallpaperHistory\"", "\"pins\"",
             "\"city\"", "\"quietNotices\"", "\"pluginStops\"", "\"stoppedPluginPermissions\"", "\"shellDisplay\"",
             "\"debugMenu\"", "\"monitor\"", "\"enabledPlugins\"", "\"pluginWidgets\"", "\"widgets\"", "\"launcherFavorites\"",
             "\"pauseExecutable\"", "\"continueExecutable\"", "\"layoutApp0\"", "\"notificationAccess\""})
        require(!has(json, key), "no personal setting is named in an exported pack");
    require(!has(describeThemePack(exportThemePack(cfg, {L"Shared", L"", L""})), L"SECRET"),
        "nor in what is shown before applying");

    // What a file brings beyond the format is not read, wherever it stands.
    const std::string hostile = pack(",\"name\":\"Hostile\",\"image\":\"C:\\\\Users\\\\OTHER\\\\image.png\","
        "\"video\":\"C:\\\\Users\\\\OTHER\\\\video.mp4\",\"pins\":[\"C:\\\\Users\\\\OTHER\\\\run.exe\"],\"city\":\"OTHER-city\","
        "\"gallery\":[\"OTHER\"],\"favorites\":[\"OTHER\"],\"wallpaperHistory\":[\"OTHER\"],\"quietNotices\":[\"OTHER\"],"
        "\"pluginStops\":[],\"stoppedPluginPermissions\":[],\"enabledPlugins\":[\"OTHER-plugin\"],\"shellDisplay\":\"OTHER\","
        "\"debugMenu\":true,\"hideTaskbar\":true,\"notificationAccess\":true,\"persistNotices\":false",
        "\"corner\":30,\"image\":\"C:\\\\Users\\\\OTHER\\\\image.png\",\"video\":\"OTHER\",\"pins\":[\"OTHER\"],"
        "\"city\":\"OTHER-city\",\"quietNotices\":[\"OTHER\"],\"pluginStops\":[],\"shellDisplay\":\"OTHER\",\"debugMenu\":true,"
        "\"widgets\":[{\"monitor\":\"OTHER\",\"x\":1}],\"enabledPlugins\":[\"OTHER-plugin\"],\"hideTaskbar\":true");
    const auto parsed = read(hostile);
    require(!has(serializeThemePack(parsed), "OTHER"), "what was not read cannot be handed on either");
    auto mine = personal();
    mine.debugMenu = false;
    mine.hideTaskbar = false;
    const auto before = mine;
    const auto undo = applyThemePack(mine, parsed);
    require(mine.corner == 30, "the look of such a file is still used");
    require(samePerson(before, mine), "a pack changes nothing but the look");
    require(mine.image == before.image && mine.video == before.video && mine.pins == before.pins && mine.city == before.city &&
        mine.gallery == before.gallery && mine.favorites == before.favorites && mine.wallpaperHistory == before.wallpaperHistory &&
        mine.quietNotices == before.quietNotices && mine.pluginStops == before.pluginStops && mine.plugins == before.plugins &&
        mine.shellDisplay == before.shellDisplay && !mine.debugMenu && !mine.hideTaskbar && mine.notificationAccess &&
        mine.persistNotices, "the wallpaper, the pins, the place, what plugins are given and the taskbar stay as they were");
    revertThemePack(mine, undo);
    require(same(mine, before), "and a revert leaves them alone as well");

    // What is said about a pack is cut to its length and loses what is not for showing.
    const auto tidy = exportThemePack(cfg, {std::wstring(100, L'n'), L"line\none\ttab\x202E" L"flip", std::wstring(300, L'd')});
    require(tidy.info.name == std::wstring(themeNameMost, L'n') && tidy.info.author == L"lineonetabflip" &&
        tidy.info.description == std::wstring(themeDescriptionMost, L'd'), "the texts of an exported pack are made fit to show");
    require(read(serializeThemePack(tidy)) == tidy, "so that the file is one that is read again");
    ThemePack unfit;
    unfit.info.name = L"bad\nname";
    unfit.face = L"bad\tface";
    unfit.widgetLook = std::wstring(40, L'x');
    const auto written = serializeThemePack(unfit);
    require(read(written) == ThemePack{}, "a text that would be refused is not written");
}

void ranges() {
    const auto wide = read(pack("", "\"corner\":99,\"spacing\":0,\"surfaceOpacity\":10,\"uiScale\":1e9,\"widgetOpacity\":0,\"tint\":7"));
    require(wide.corner == 32 && wide.spacing == 4 && wide.surfaceOpacity == 50 && wide.uiScale == 200 &&
        wide.widgetOpacity == 35 && wide.tint == 3, "a number beyond the format is brought to its end");
    const auto narrow = read(pack("", "\"corner\":-5,\"spacing\":1e400,\"surfaceOpacity\":-1e400,\"uiScale\":-0.5,"
        "\"widgetOpacity\":100000000000000000000000000000000000000000,\"tint\":2.9"));
    require(narrow.corner == 0 && narrow.spacing == 24 && narrow.surfaceOpacity == 50 && narrow.uiScale == 75 &&
        narrow.widgetOpacity == 100 && narrow.tint == 2, "also one that no number type holds");
    require(read(pack("", "\"corner\":0e999,\"spacing\":123456789012345678901234567890e-25")).corner == 0,
        "a zero with a huge exponent is zero");
    // This version takes less than the format allows.
    const auto usable = usableThemePack(read(pack("", "\"corner\":0,\"spacing\":24,\"surfaceOpacity\":50,\"uiScale\":200")));
    require(usable.corner == 16 && usable.spacing == 16 && usable.surfaceOpacity == 75 && usable.uiScale == 130,
        "what is applied is within the ranges of the settings");
    Config cfg;
    applyThemePack(cfg, read(pack("", "\"corner\":0,\"uiScale\":75,\"spacing\":4,\"surfaceOpacity\":50,\"tint\":3")));
    require(cfg.corner == 16 && cfg.uiScale == 80 && cfg.spacing == 6 && cfg.surfaceOpacity == 75 && cfg.tint == 3,
        "so that the settings are those a restart would read");

    const auto kinds = read(pack(",\"name\":7,\"author\":null", "\"corner\":\"26\",\"light\":1,\"glass\":\"yes\",\"tint\":true,"
        "\"face\":12,\"modules\":\"1,2\",\"widgetLook\":[],\"face2\":\"x\",\"spacing\":12"));
    require(kinds == [] { ThemePack only; only.spacing = 12; return only; }(),
        "a setting of another kind is left out and the others are used");
    require(read(pack("", "\"face\":\"\",\"widgetLook\":\"\"")) == ThemePack{}, "an empty text names nothing");
    require(read(pack(",\"appearance\":[1,2]")) == ThemePack{}, "nor does a look that is no object");

    const auto modules = read(pack("", "\"modules\":[3,3,8,0,10,2.5,\"x\",null,-1,1,1e2]"));
    require(modules.modules == std::vector<int>{3, 1}, "only items of the bar that exist, each once");
    require(usableThemePack(modules).modules == std::vector<int>{3, 1, 5, 7}, "the clock and the control centre stay on the bar");
    require(usableThemePack(read(pack("", "\"modules\":[]"))).modules == std::vector<int>{5, 7}, "also when none is named");

    const auto look = read(pack("", "\"widgetLook\":\"neon\",\"face\":\"" + std::string(64, 'F') + "\""));
    require(look.widgetLook == std::wstring(L"neon") && look.face == std::wstring(64, L'F'), "the format keeps a look it has no list of");
    const auto here = usableThemePack(look);
    require(!here.widgetLook && here.face == std::wstring(lookLimits::faceMost, L'F'),
        "this version uses the looks it knows and a face name it can keep");
    Config kept;
    const auto was = kept;
    const auto undo = applyThemePack(kept, read(pack("", "\"widgetLook\":\"neon\"")));
    require(same(kept, was) && undo == ThemePackUndo{} && themePackEmpty(read(pack("", "\"widgetLook\":\"neon\""))),
        "a pack with nothing for this version changes nothing");
    require(!themePackEmpty(look) && themePackEmpty(ThemePack{}), "and one with a face is not empty");
}

void refusals() {
    using E = ThemePackError;
    for (const char* text : {"", " ", "{", "}", "[]", "1", "\"themePackVersion\"", "null", "{\"themePackVersion\":1,}",
             "{\"themePackVersion\":1} x", "{\"themePackVersion\":1}{}", "{themePackVersion:1}", "{'themePackVersion':1}",
             "{\"themePackVersion\":1 // comment\n}", "{\"themePackVersion\":1,\"themePackVersion\":1}",
             "{\"themePackVersion\":1,\"appearance\":{\"corner\":1,\"corner\":2}}", "{\"themePackVersion\":01}",
             "{\"themePackVersion\":1.}", "{\"themePackVersion\":.5}", "{\"themePackVersion\":+1}", "{\"themePackVersion\":1e}",
             "{\"themePackVersion\":-}", "{\"themePackVersion\":1,\"name\":\"open}", "{\"themePackVersion\":1,\"name\":\"\\x41\"}",
             "{\"themePackVersion\":1,\"name\":\"\\u12\"}", "{\"themePackVersion\":1,\"name\":\"\\ud800\"}",
             "{\"themePackVersion\":1,\"name\":\"\\ud800\\u0041\"}", "{\"themePackVersion\":1,\"name\":\"\\udc00\"}",
             "{\"themePackVersion\":1,\"name\":\"a\tb\"}", "{\"themePackVersion\":1,\"name\":\"a\nb\"}",
             "{\"themePackVersion\":1,\"name\":\"\xC3\"}", "{\"themePackVersion\":1,\"name\":\"\xC0\x80\"}",
             "{\"themePackVersion\":1,\"name\":\"\xED\xA0\x80\"}", "{\"themePackVersion\":1,\"name\":\"\xF4\x90\x80\x80\"}",
             "{\"themePackVersion\":1,\"name\":\"\xFF\"}", "{\"themePackVersion\":1,\"x\":tru}", "{\"themePackVersion\":1,\"x\":nul}",
             "{\"themePackVersion\":1,\"x\":[1,]}", "{\"themePackVersion\":1,\"x\":[1 2]}", "{\"themePackVersion\":1 \"x\":1}"})
        require(refusal(text) == E::malformed, "what is not exactly one JSON object is refused");
    require(refusal(std::string("{\"themePackVersion\":1,\"name\":\"a\0b\"}", 35)) == E::malformed, "also with a zero byte in it");

    // Deeper than any theme is. Neither that nor a file of nothing but brackets may take the stack.
    require(refusal("{\"themePackVersion\":1,\"x\":" + std::string(40, '[') + std::string(40, ']') + "}") == E::malformed,
        "too many lists inside each other are refused");
    require(read("{\"themePackVersion\":1,\"x\":" + std::string(15, '[') + std::string(15, ']') + "}") == ThemePack{},
        "a few are read past");
    require(refusal(std::string(themePackMostBytes, '[')) == E::malformed && refusal(std::string(themePackMostBytes, '{')) == E::malformed,
        "a file of opening brackets is refused without harm");

    const std::string padded = pack("", "\"corner\":30") + std::string(themePackMostBytes, ' ');
    require(refusal(padded) == E::tooLarge, "a file over 64 KiB is not read");
    require(refusal(std::string(themePackMostBytes + 1, ' ')) == E::tooLarge, "whatever is in it");
    require(read(padded.substr(0, themePackMostBytes)).corner == 30, "one of exactly 64 KiB is");

    for (const char* text : {"{}", "{\"name\":\"x\"}", "{\"themePackVersion\":2}", "{\"themePackVersion\":0}",
             "{\"themePackVersion\":1.5}", "{\"themePackVersion\":\"1\"}", "{\"themePackVersion\":true}",
             "{\"themePackVersion\":null}", "{\"themePackVersion\":-1}", "{\"schemaVersion\":1,\"corner\":20}",
             "{\"appearance\":{\"themePackVersion\":1}}"})
        require(refusal(text) == E::version, "a file of another version, or one that is no pack, is refused");
    require(read("{\"themePackVersion\":1.0}") == ThemePack{} && read("{\"themePackVersion\":1e0}") == ThemePack{} &&
        read(" \r\n\t{ \"themePackVersion\" : 1 } \n") == ThemePack{}, "the version may be written in any way a 1 can be");

    for (const char* member : {"\"name\":\"a\\u0007b\"", "\"name\":\"a\\nb\"", "\"name\":\"a\\tb\"", "\"name\":\"\\u0000\"",
             "\"author\":\"a\\u001bb\"", "\"description\":\"a\\rb\"", "\"name\":\"a\\u007fb\"", "\"name\":\"a\\u0085b\"",
             "\"name\":\"safe\\u202egnp.exe\"", "\"name\":\"a\\u2028b\"", "\"name\":\"a\\u2066b\"", "\"author\":\"\\ufeffa\"",
             "\"name\":\"a\xE2\x80\xAE" "b\"", "\"name\":\"\\b\"", "\"name\":\"\\f\""})
        require(refusal(pack(std::string(",") + member)) == E::text, "a text with a character that is not for showing is refused");
    for (const char* member : {"\"face\":\"a\\u0007b\"", "\"face\":\"a\\nb\"", "\"widgetLook\":\"a\\u0000b\"", "\"face\":\"a\\u202eb\""})
        require(refusal(pack("", member)) == E::text, "also in the name of a face or a look");

    const auto named = [](const char* key, std::size_t count, const std::string& one = "x") {
        std::string text;
        for (std::size_t i = 0; i < count; ++i) text += one;
        return std::string(",\"") + key + "\":\"" + text + "\"";
    };
    require(read(pack(named("name", themeNameMost))).info.name.size() == themeNameMost &&
        read(pack(named("author", themeAuthorMost))).info.author.size() == themeAuthorMost &&
        read(pack(named("description", themeDescriptionMost))).info.description.size() == themeDescriptionMost,
        "a text of the full length is read");
    require(refusal(pack(named("name", themeNameMost + 1))) == E::text && refusal(pack(named("author", themeAuthorMost + 1))) == E::text &&
        refusal(pack(named("description", themeDescriptionMost + 1))) == E::text, "one that is longer is refused");
    require(refusal(pack("", "\"face\":\"" + std::string(themeFaceMost + 1, 'f') + "\"")) == E::text &&
        refusal(pack("", "\"widgetLook\":\"" + std::string(33, 'w') + "\"")) == E::text, "as the name of a face or a look");
    // The length is in characters, however many bytes or units one takes: 🌙 is four bytes, and two units on Windows.
    require(read(pack(named("name", themeNameMost, "\xF0\x9F\x8C\x99"))).info.name.size() == themeNameMost * (sizeof(wchar_t) == 2 ? 2 : 1),
        "characters beyond the first plane count once each");
    require(refusal(pack(named("name", themeNameMost + 1, "\xF0\x9F\x8C\x99"))) == E::text, "and are not let past the length");
    require(read(pack(",\"name\":\"\\ud83c\\udf19 \\u6708 \\\"q\\\" \\\\ \\/\"")).info.name == L"🌙 月 \"q\" \\ /",
        "escapes are read, pairs as one character");
    ThemePackError why = ThemePackError::malformed;
    require(parseThemePack(pack("")) && parseThemePack(pack(""), &why) && why == E::none, "the reason is optional, and cleared");
}

void applyAndUndo() {
    auto cfg = personal();
    cfg.systemTheme = true;
    cfg.widget(BuiltInWidget::weather).dress(WidgetLook::clear);
    cfg.widget(BuiltInWidget::stats).style = L"style-of-a-later-version";
    const auto before = cfg;
    ThemePack night;
    night.light = false; night.glass = true; night.wallAccent = false; night.ambientMedia = true; night.tint = 1;
    night.corner = 30; night.spacing = 8; night.surfaceOpacity = 100; night.uiScale = 90; night.face = L"Segoe UI";
    night.modules = std::vector<int>{1, 5, 7}; night.dockAlways = false; night.dockIndicator = true; night.widgetOpacity = 90;
    night.widgetLook = L"light";
    const auto undo = applyThemePack(cfg, night);
    require(!cfg.light && !cfg.systemTheme && cfg.glass && !cfg.wallAccent && cfg.ambientMedia && cfg.tint == 1 &&
        cfg.corner == 30 && cfg.spacing == 8 && cfg.surfaceOpacity == 100 && cfg.uiScale == 90 && cfg.face == L"Segoe UI" &&
        cfg.modules == std::vector<int>{1, 5, 7} && !cfg.dockAlways && cfg.dockIndicator && cfg.widgetOpacity == 90,
        "a pack is applied in full");
    for (const auto& widget : cfg.widgets) require(widget.style == L"light", "to every built-in widget");
    require(!same(cfg, before) && samePerson(before, cfg), "and to nothing else");
    revertThemePack(cfg, undo);
    require(same(cfg, before), "one revert gives back exactly the settings from before");
    require(cfg.systemTheme && cfg.widget(BuiltInWidget::weather).style == L"clear" &&
        cfg.widget(BuiltInWidget::stats).style == L"style-of-a-later-version",
        "with following Windows, and each widget's own style, even one that this version does not know");

    // A pack with one setting keeps only that, and what was changed afterwards stays.
    ThemePack round;
    round.corner = 32;
    auto partial = before;
    const auto small = applyThemePack(partial, round);
    ThemePack expectedBefore;
    expectedBefore.corner = before.corner;
    require(small.before.corner == before.corner && !small.systemTheme && small.widgetStyles.empty() &&
        small.before == expectedBefore, "only what the pack changed is remembered");
    require(partial.systemTheme && partial.light == before.light, "a pack without a colour mode goes on following Windows");
    partial.tint = 0;
    partial.city = L"moved";
    partial.widgets.pop_back();
    revertThemePack(partial, small);
    require(partial.corner == before.corner && partial.tint == 0 && partial.city == L"moved" &&
        partial.widgets.size() + 1 == before.widgets.size(), "a revert takes back the pack and nothing that came later");

    // A widget that was removed after the pack was applied gets nothing back, and nothing else gets its style.
    auto fewer = before;
    const auto looked = applyThemePack(fewer, night);
    fewer.widgets.erase(fewer.widgets.begin());
    revertThemePack(fewer, looked);
    require(fewer.widgets.size() + 1 == before.widgets.size() && fewer.widgets[0] == before.widgets[1], "the others get theirs");
}

void description() {
    ThemePack pack = read(::pack(",\"name\":\"Dawn\",\"author\":\"A\",\"description\":\"Soft\"", "\"light\":true,\"glass\":false,"
        "\"tint\":2,\"corner\":0,\"uiScale\":200,\"face\":\"Yu Gothic UI\",\"modules\":[1,2],\"dockAlways\":true,"
        "\"widgetLook\":\"clear\",\"ambientMedia\":true,\"wallAccent\":false,\"spacing\":10,\"surfaceOpacity\":90,"
        "\"dockIndicator\":false,\"widgetOpacity\":80"));
    const auto text = describeThemePack(pack);
    for (const wchar_t* part : {L"名前: Dawn", L"作者: A", L"説明: Soft", L"カラーモード: ライト", L"マテリアル: ソフト半透明",
             L"アクセント: アンバー", L"角丸: 16 DIP", L"インターフェイス倍率: 130%", L"表示フォント: Yu Gothic UI",
             L"トップバーの項目: 4 個", L"Dock: 常時表示", L"ウィジェットのスタイル: 透過", L"アルバムアートの色共鳴: オン",
             L"壁紙からアクセントを取得: オフ", L"モジュールの余白: 10 DIP", L"素材の不透明度: 90%", L"Dock の下端のバー: オフ",
             L"プラグインのウィジェットの不透明度: 80%"})
        require(has(text, part), "the summary names each setting with the value it would get here");
    const auto none = describeThemePack(ThemePack{});
    require(has(none, L"(名前なし)") && has(none, L"入っていません") && !has(none, L"作者") && !has(none, L"変更する設定"),
        "a pack with nothing in it says so");
    ThemePack one;
    one.corner = 20;
    const auto single = describeThemePack(one);
    require(has(single, L"角丸: 20 DIP") && !has(single, L"カラーモード") && !has(single, L"Dock"), "only what the pack has is listed");
}

std::vector<std::uint8_t> picture(std::size_t width, std::size_t height, std::size_t stride, Rgb color, bool bgra = true) {
    std::vector<std::uint8_t> pixels(stride * height, 0x5A); // The bytes between the rows are no pixels.
    for (std::size_t y = 0; y < height; ++y)
        for (std::size_t x = 0; x < width; ++x) {
            auto* pixel = &pixels[y * stride + x * 4];
            pixel[0] = bgra ? color.b : color.r; pixel[1] = color.g; pixel[2] = bgra ? color.r : color.b; pixel[3] = 255;
        }
    return pixels;
}
void paint(std::vector<std::uint8_t>& pixels, std::size_t stride, std::size_t left, std::size_t top, std::size_t right,
    std::size_t bottom, Rgb color, std::uint8_t alpha = 255) {
    for (std::size_t y = top; y < bottom; ++y)
        for (std::size_t x = left; x < right; ++x) {
            auto* pixel = &pixels[y * stride + x * 4];
            pixel[0] = color.b; pixel[1] = color.g; pixel[2] = color.r; pixel[3] = alpha;
        }
}
bool mostly(std::optional<Rgb> color, char channel) {
    if (!color) return false;
    const int r = color->r, g = color->g, b = color->b;
    return channel == 'r' ? r > 180 && g < 90 && b < 90 : channel == 'g' ? g > 180 && r < 90 && b < 90 : b > 180 && r < 90 && g < 90;
}

void accentOfPicture() {
    using ui::extractAmbientAccent;
    const auto blue = picture(16, 16, 16 * 4, {0, 0, 255});
    require(extractAmbientAccent(blue.data(), 16, 16, 16 * 4) == Rgb{0, 0, 255}, "a blue picture gives its blue");
    require(extractAmbientAccent(blue.data(), 16, 16, 16 * 4, false) == Rgb{255, 0, 0}, "read red first, the same bytes are red");
    const auto rgba = picture(16, 16, 16 * 4, {0, 0, 255}, false);
    require(extractAmbientAccent(rgba.data(), 16, 16, 16 * 4, false) == Rgb{0, 0, 255} &&
        extractAmbientAccent(rgba.data(), 16, 16, 16 * 4, true) == Rgb{255, 0, 0}, "and the other way round");

    // A vivid part decides, not the grey around it that covers more.
    auto cover = picture(64, 64, 64 * 4 + 12, {128, 128, 128});
    paint(cover, 64 * 4 + 12, 8, 8, 40, 40, {230, 20, 30});
    require(mostly(extractAmbientAccent(cover.data(), 64, 64, 64 * 4 + 12), 'r'), "red on grey gives red");
    paint(cover, 64 * 4 + 12, 0, 48, 64, 64, {250, 250, 250});
    paint(cover, 64 * 4 + 12, 48, 0, 64, 48, {6, 6, 8});
    require(mostly(extractAmbientAccent(cover.data(), 64, 64, 64 * 4 + 12), 'r'), "white and black beside it change nothing");
    // The reds on both sides of where the colour wheel starts are one hue.
    auto reds = picture(32, 32, 32 * 4, {255, 0, 40});
    paint(reds, 32 * 4, 0, 16, 32, 32, {255, 40, 0});
    require(mostly(extractAmbientAccent(reds.data(), 32, 32, 32 * 4), 'r'), "a hue is taken together with its neighbours");
    // More of a paler colour does not win against less of a vivid one of the same lightness.
    auto two = picture(40, 40, 40 * 4, {170, 100, 100});
    require(extractAmbientAccent(two.data(), 40, 40, 40 * 4) == Rgb{170, 100, 100}, "a pale colour alone is taken");
    paint(two, 40 * 4, 0, 0, 40, 16, {20, 200, 60});
    require(extractAmbientAccent(two.data(), 40, 40, 40 * 4) == Rgb{20, 200, 60}, "but less of a vivid one counts for more");

    // Without colour there is none to take.
    auto grey = picture(48, 48, 48 * 4, {0, 0, 0});
    for (std::size_t y = 0; y < 48; ++y)
        paint(grey, 48 * 4, 0, y, 48, y + 1, {static_cast<std::uint8_t>(y * 5), static_cast<std::uint8_t>(y * 5), static_cast<std::uint8_t>(y * 5)});
    require(!extractAmbientAccent(grey.data(), 48, 48, 48 * 4), "a picture in greys gives none");
    for (const Rgb flat : {Rgb{0, 0, 0}, Rgb{255, 255, 255}, Rgb{12, 4, 4}, Rgb{250, 244, 244}, Rgb{120, 112, 108}}) {
        const auto pixels = picture(8, 8, 32, flat);
        require(!extractAmbientAccent(pixels.data(), 8, 8, 32), "nor do black, white and what is almost grey");
    }
    auto speck = picture(64, 64, 64 * 4, {128, 128, 128});
    paint(speck, 64 * 4, 0, 0, 4, 4, {255, 0, 0});
    require(!extractAmbientAccent(speck.data(), 64, 64, 64 * 4), "a speck of colour is not the picture");
    auto clear = picture(16, 16, 64, {0, 0, 255});
    paint(clear, 64, 0, 0, 16, 16, {0, 0, 255}, 0);
    require(!extractAmbientAccent(clear.data(), 16, 16, 64), "what cannot be seen has no colour");
    paint(clear, 64, 0, 0, 16, 8, {0, 200, 0}, 255);
    require(mostly(extractAmbientAccent(clear.data(), 16, 16, 64), 'g'), "only the part that can be seen counts");

    require(!extractAmbientAccent(nullptr, 16, 16, 64) && !extractAmbientAccent(blue.data(), 0, 0, 0) &&
        !extractAmbientAccent(blue.data(), 3, 16, 64) && !extractAmbientAccent(blue.data(), 16, 3, 64) &&
        !extractAmbientAccent(blue.data(), 16, 16, 63), "no pixels, a tiny picture or rows too short give none");
    require(extractAmbientAccent(blue.data(), 4, 4, 64) == Rgb{0, 0, 255}, "four pixels a side are enough");

    // A large picture is read at the same few places, so it costs no more and always gives the same.
    const std::size_t wide = 3840, high = 2160, stride = wide * 4;
    std::vector<std::uint8_t> large(stride * high, 0); // Nothing but the places that are read is filled in.
    const std::size_t stepX = wide / ui::ambientSampleSide, stepY = high / ui::ambientSampleSide;
    for (std::size_t row = 0; row < ui::ambientSampleSide; ++row)
        for (std::size_t column = 0; column < ui::ambientSampleSide; ++column)
            paint(large, stride, column * stepX + stepX / 2, row * stepY + stepY / 2, column * stepX + stepX / 2 + 1,
                row * stepY + stepY / 2 + 1, {30, 60, 240});
    const auto first = extractAmbientAccent(large.data(), wide, high, stride);
    require(first == Rgb{30, 60, 240}, "a 4K picture is read at 48 by 48 places and nowhere else");
    require(extractAmbientAccent(large.data(), wide, high, stride) == first, "and gives the same every time");
}

void readable() {
    using ui::contrastRatio;
    using ui::ensureAmbientContrast;
    require(ui::relativeLuminance({0, 0, 0}) == 0 && std::abs(ui::relativeLuminance({255, 255, 255}) - 1) < 1e-9 &&
        std::abs(contrastRatio({0, 0, 0}, {255, 255, 255}) - 21) < 1e-9 && contrastRatio({9, 9, 9}, {9, 9, 9}) == 1 &&
        contrastRatio({10, 200, 30}, {200, 10, 30}) == contrastRatio({200, 10, 30}, {10, 200, 30}),
        "luminance and contrast are those of WCAG");
    require(std::abs(contrastRatio({119, 119, 119}, {255, 255, 255}) - 4.48) < .01, "as its known values show");

    const std::vector<Rgb> accents{{0, 0, 255}, {255, 0, 0}, {0, 255, 0}, {255, 255, 0}, {255, 0, 255}, {0, 255, 255}, {0, 0, 0},
        {255, 255, 255}, {128, 128, 128}, {181, 230, 211}, {22, 106, 82}, {30, 60, 240}, {90, 20, 20}, {250, 240, 200}, {1, 2, 3}};
    // The surfaces of both themes, their lightest and darkest, and the greys on which neither end stands out much.
    const std::vector<Rgb> grounds{{32, 34, 40}, {43, 46, 53}, {56, 61, 71}, {25, 27, 32}, {245, 246, 248}, {255, 255, 255},
        {228, 231, 236}, {236, 238, 241}, {0, 0, 0}, {117, 117, 117}, {119, 119, 119}, {128, 128, 128}, {200, 40, 40}, {20, 60, 200}};
    for (const auto ground : grounds)
        for (const auto accent : accents) {
            const auto text = ensureAmbientContrast(accent, ground);
            require(contrastRatio(text, ground) >= 4.5, "text in the accent is at least 4.5 from its background");
            require(contrastRatio(ensureAmbientContrast(accent, ground, 3.0), ground) >= 3.0, "a surface in it at least 3");
            if (contrastRatio(accent, ground) >= 4.5) require(text == accent, "a colour that is readable stays as it is");
            require(ensureAmbientContrast(text, ground) == text, "and one that was made readable is not moved again");
        }
    // What the app writes on a surface filled with the accent is in the base or the card of the theme. The accent
    // is made readable on the hover surface, which lies between those and the accent, so they are readable on it.
    struct Surfaces { Rgb hover, text; std::vector<Rgb> inks; };
    const std::vector<Surfaces> themes{{{56, 61, 71}, {241, 243, 246}, {{32, 34, 40}, {43, 46, 53}}},
        {{228, 231, 236}, {32, 36, 42}, {{245, 246, 248}, {255, 255, 255}}}};
    for (const auto& theme : themes)
        for (const auto art : accents) {
            const auto fill = ensureAmbientContrast(ui::mixRgb(art, theme.text, .3), theme.hover);
            for (const auto ink : theme.inks)
                require(contrastRatio(ink, fill) >= 4.5, "what is written on a surface in the accent is readable too");
        }
    // No more than needed, and the hue stays: blue on the dark theme becomes a lighter blue, not white.
    const Rgb dark{56, 61, 71}, light{228, 231, 236};
    const auto onDark = ensureAmbientContrast({0, 0, 255}, dark), onLight = ensureAmbientContrast({255, 255, 0}, light);
    require(onDark.b == 255 && onDark.r == onDark.g && onDark.r > 0 && onDark.r < 200 && contrastRatio(onDark, dark) < 4.7,
        "a colour too dark for the dark theme is lightened just far enough");
    require(onLight.b == 0 && onLight.r == onLight.g && onLight.r < 255 && onLight.r > 60 && contrastRatio(onLight, light) < 4.7,
        "one too light for the light theme is darkened just far enough");
    require(ensureAmbientContrast({10, 10, 10}, dark) != Rgb{255, 255, 255} && ensureAmbientContrast({10, 10, 10}, dark).r > 150,
        "a colour darker than a dark background goes past it to the light side");
    // A ratio that no colour has on this background gives the end that comes closest; none is asked for nothing.
    require(ensureAmbientContrast({100, 100, 100}, {119, 119, 119}, 7.0) == Rgb{0, 0, 0} &&
        ensureAmbientContrast({100, 100, 100}, {60, 60, 60}, 21.0) == Rgb{255, 255, 255}, "what cannot be reached ends at black or white");
    require(ensureAmbientContrast({1, 2, 3}, {1, 2, 3}, 1.0) == Rgb{1, 2, 3} &&
        ensureAmbientContrast({1, 2, 3}, {1, 2, 3}, std::numeric_limits<double>::quiet_NaN()) == Rgb{1, 2, 3},
        "and a ratio that asks for nothing changes nothing");
}

void transition() {
    using ui::AmbientColorTransition;
    require(ui::ambientTransitionMs == 320.0, "the change takes as long as a change of the whole screen");
    const Rgb mint{181, 230, 211}, red{240, 60, 60}, blue{60, 60, 240};
    AmbientColorTransition accent;
    require(!accent.active() && accent.current() == Rgb{}, "nothing moves before there is a colour");
    accent.retarget(mint, 1000, true);
    require(!accent.active() && accent.current() == mint && accent.advance(1000) == mint, "the first colour is there at once");
    accent.retarget(mint, 1500, true);
    require(!accent.active(), "the colour it already has starts nothing");

    accent.retarget(red, 2000, true);
    require(accent.active() && accent.current() == mint && accent.target() == red, "another colour starts from the one shown");
    require(accent.advance(2000) == mint && accent.advance(1900) == mint && accent.active(), "at the start, or before, nothing has moved");
    const auto early = accent.advance(2080), half = accent.advance(2160), late = accent.advance(2319);
    require(early.r > mint.r && early.r < half.r && half.r < late.r && late.r <= red.r && early.g < mint.g && half.g < early.g,
        "every channel moves towards the new colour");
    // 1 - (1 - 1/2)^3 of the way at half the time.
    require(half == ui::mixRgb(mint, red, .875), "fast at first and slower towards the end");
    require(accent.active(), "one millisecond before the end it still moves");
    require(accent.advance(2320) == red && !accent.active() && accent.current() == red,
        "after 320 ms it is exactly the new colour and at rest");
    require(accent.advance(5000) == red && accent.advance(0) == red && !accent.active(), "where it stays, with nothing left to do");

    // A new colour on the way takes over from where the change has got to, without a jump.
    accent.retarget(blue, 6000, true);
    const auto midway = accent.advance(6100);
    accent.retarget(mint, 6100, true);
    require(accent.active() && accent.current() == midway && accent.advance(6100) == midway, "a change on the way goes on from there");
    require(accent.advance(6300) != mint && (accent.advance(6419), accent.active()) && accent.advance(6420) == mint && !accent.active(),
        "and takes its own 320 ms");
    // The same colour again leaves a change as it is.
    accent.retarget(red, 7000, true);
    accent.advance(7100);
    accent.retarget(red, 7100, true);
    require(accent.advance(7320) == red && !accent.active(), "asking for the colour it is going to does not start over");

    accent.retarget(blue, 8000, true);
    accent.retarget(mint, 8010, false);
    require(!accent.active() && accent.current() == mint && accent.target() == mint, "without animation it is there at once");
    accent.retarget(blue, 9000, true);
    require(accent.finish() == blue && !accent.active(), "it can be told to arrive");
    accent.retarget(red, 9100, true);
    require(accent.advance(std::numeric_limits<double>::quiet_NaN()) == red && !accent.active(), "a time that is no number ends it");
    accent.retarget(blue, 9200, true);
    require(accent.advance(std::numeric_limits<double>::infinity()) == blue && !accent.active(), "as does one without end");

    AmbientColorTransition none(0), quick(100);
    none.retarget(mint, 0, true);
    none.retarget(red, 10, true);
    require(!none.active() && none.current() == red, "without a duration there is no change to wait for");
    quick.retarget(mint, 0, true);
    quick.retarget(red, 0, true);
    require(quick.active() && quick.advance(50) != red && (quick.advance(99), quick.active()) && quick.advance(100) == red &&
        !quick.active(), "another duration is kept");

    // Each colour on the way is made readable, since the way from one readable colour to another may not be.
    const Rgb ground{56, 61, 71};
    AmbientColorTransition shown;
    shown.retarget(ui::ensureAmbientContrast({255, 40, 40}, ground), 0, true);
    shown.retarget(ui::ensureAmbientContrast({40, 40, 255}, ground), 0, true);
    int frames = 0;
    for (double now = 0; shown.active(); now += 1000.0 / 60, ++frames)
        require(ui::contrastRatio(ui::ensureAmbientContrast(shown.advance(now), ground), ground) >= 4.5,
            "every frame of the change is readable");
    require(frames >= 19 && frames <= 21, "and at 60 Hz the frames end after the twentieth");
}
}

int main() {
    roundTrip();
    nothingPersonal();
    ranges();
    refusals();
    applyAndUndo();
    description();
    accentOfPicture();
    readable();
    transition();
    std::puts("theme pack and ambient colour ok");
}
