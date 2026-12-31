// The parsers of the three bridge samples (workspace-bridge, everything-search, obs-status) without the programs
// they read from. All the input here is made up.
#include "../../samples/plugins/everything-search/everything.h"
#include "../../samples/plugins/obs-status/obs.h"
#include "../../samples/plugins/workspace-bridge/state.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace {
void require(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "bridge-plugins: %s\n", message);
    std::exit(1);
}

void json() {
    const auto read = bridge::parseJson("\xEF\xBB\xBF {\"a\": [1, -2.5e1, true, null, \"x\\u00e9\\ud83d\\ude00\\n\"], "
        "\"b\": {\"c\": \"d\"}, \"b\": {\"c\": \"e\"}} \r\n");
    require(read.has_value(), "a whole value is read");
    const auto& list = (*read)["a"].items();
    require(list.size() == 5 && list[0].number() == 1 && list[1].number() == -25 && list[2].boolean() &&
        list[3].type() == bridge::Json::Type::null && list[4].text() == "x\xC3\xA9\xF0\x9F\x98\x80\n",
        "numbers, words and escapes");
    require((*read)["b"]["c"].text() == "e", "the last of a repeated name counts");
    require((*read)["none"]["deeper"].text().empty() && (*read)["a"]["c"].number(7) == 7, "missing is the fallback");
    for (const char* bad : {"", "{", "[1,]", "{\"a\":}", "{a:1}", "01", "1.", "-", "tru", "\"a", "\"\\x\"",
            "\"\\u12\"", "[1] 2", "\"a\nb\""})
        require(!bridge::parseJson(bad), "malformed text is refused");
    require(!bridge::parseJson(std::string(100000, '[')), "too deep is refused");
    std::string many = "[0";
    for (std::size_t i = 0; i < bridge::jsonValues; ++i) many += ",0";
    require(!bridge::parseJson(many + "]"), "too many values are refused");

    require(bridge::shown("a\x01\x1b\xE2\x80\xAE" "b\xFF", 10) == u"ab\uFFFD", "the unseen are left out");
    require(bridge::shown("ab\xF0\x9F\x98\x80", 3) == u"ab", "no half of a surrogate pair");
    require(bridge::shown("ab\xF0\x9F\x98\x80", 4) == u"ab\U0001F600", "a whole pair fits");
}

const char* glaze = R"({"messageType":"client_response","clientMessage":"query workspaces","error":null,
"success":true,"data":{"workspaces":[
 {"type":"workspace","name":"1","displayName":null,"parentId":"left","hasFocus":false,"isDisplayed":true,
  "children":[{"type":"split","children":[{"type":"window"},{"type":"window"}]},{"type":"window"}]},
 {"type":"workspace","name":"2","displayName":"web","parentId":"right","hasFocus":true,"isDisplayed":true,"children":[]},
 {"type":"workspace","name":"3","parentId":"left","hasFocus":false,"isDisplayed":false,"children":[]}]}})";

const char* komorebi = R"({"is_paused":true,"monitors":{"focused":1,"elements":[
 {"name":"A","workspaces":{"focused":0,"elements":[
   {"name":null,"containers":{"focused":0,"elements":[{"windows":{"focused":0,"elements":[{},{}]}}]},
    "floating_windows":{"focused":0,"elements":[{}]},"monocle_container":null,"maximized_window":null}]}},
 {"name":"B","workspaces":{"focused":1,"elements":[
   {"name":"mail","containers":{"elements":[]},"floating_windows":[{}],"maximized_window":{"title":"secret"}},
   {"name":"code","containers":{"elements":[]},"monocle_container":{"windows":{"elements":[{}]}}}]}}]}})";

void workspaceState() {
    using namespace workspaces;
    const auto left = parseGlazeWmState(glaze);
    require(left.problem == Problem::none && left.state.monitors == 2 && left.state.list.size() == 3 &&
        left.state.left == 0 && !left.state.paused, "GlazeWM workspaces are read");
    const auto& list = left.state.list;
    require(list[0].name == u"1" && list[0].monitor == 0 && list[0].displayed && !list[0].focused &&
        list[0].windows == 3, "windows inside splits are counted");
    require(list[1].name == u"3" && list[1].monitor == 0 && !list[1].displayed, "a monitor's workspaces are together");
    require(list[2].name == u"web" && list[2].monitor == 1 && list[2].focused, "the display name is shown");

    const auto right = parseKomorebiState(komorebi);
    require(right.problem == Problem::none && right.state.paused && right.state.monitors == 2 &&
        right.state.list.size() == 3, "komorebi state is read");
    const auto& spaces = right.state.list;
    require(spaces[0].name == u"1" && spaces[0].windows == 3 && spaces[0].displayed && !spaces[0].focused,
        "a workspace without a name has its number, and floating windows count");
    require(spaces[1].name == u"mail" && spaces[1].windows == 2 && !spaces[1].displayed,
        "a maximized window and an array of floating windows count");
    require(spaces[2].name == u"code" && spaces[2].windows == 1 && spaces[2].focused && spaces[2].monitor == 1,
        "the focused workspace of the focused monitor");

    for (const auto provider : {Provider::glazewm, Provider::komorebi}) {
        require(parseState(provider, "").problem == Problem::malformed, "nothing printed");
        require(parseState(provider, "Error: could not connect").problem == Problem::malformed, "a message");
        require(parseState(provider, "{\"monitors\":{\"elements\":[").problem == Problem::malformed, "cut off");
        require(parseState(provider, "{}").problem == Problem::unexpected, "without the parts that are read");
        require(parseState(provider, "[]").problem == Problem::unexpected, "another kind of value");
    }
    require(parseGlazeWmState(R"({"success":false,"error":"no"})").problem == Problem::refused, "a refusal");
    require(parseGlazeWmState(R"({"data":{"workspaces":[{}]}})").problem == Problem::unexpected, "no name");
    require(parseKomorebiState(R"({"monitors":{"elements":[{}]}})").problem == Problem::unexpected, "no workspaces");
    const auto none = parseGlazeWmState(R"({"success":true,"data":{"workspaces":[]}})");
    require(none.problem == Problem::none && none.state.list.empty() && none.state.monitors == 0, "an empty state");

    std::string many = R"({"data":{"workspaces":[)";
    for (std::size_t i = 0; i < workspaceLimit + 3; ++i)
        many += std::string(i ? "," : "") + R"({"name":")" + std::string(100, 'n') + R"(","parentId":"m"})";
    const auto capped = parseGlazeWmState(many + "]}}");
    require(capped.state.list.size() == workspaceLimit && capped.state.left == 3 &&
        capped.state.list[0].name.size() == nameUnits, "the list and the names are bounded");

    require(choose(u"auto", true, true) == Provider::komorebi && choose(u"auto", true, false) == Provider::glazewm &&
        choose(u"glazewm", true, true) == Provider::glazewm && !choose(u"glazewm", false, true) &&
        !choose(u"komorebi", true, false) && !choose(u"auto", false, false) &&
        choose(u"other", false, true) == Provider::komorebi, "only a running window manager is asked");
}

void everythingSearch() {
    using everything::parseResults;
    using everything::searchArguments;
    require(searchArguments(u"report 2026", 8) == u"-cp 65001 -n 8 \"report\" \"2026\"", "each word is quoted");
    require(searchArguments(u"  年次\u3000報告  ", 3) == u"-cp 65001 -n 3 \"年次\" \"報告\"", "both kinds of space");
    require(searchArguments(u"a&b | c>d %PATH%", 8) == u"-cp 65001 -n 8 \"a&b\" \"|\" \"c>d\" \"%PATH%\"",
        "there is no command interpreter to mind");
    require(searchArguments(u"C:\\Users\\ x", 8) == u"-cp 65001 -n 8 \"C:\\Users\" \"x\"",
        "no backslash before a closing quote");
    require(searchArguments(u"a-b c/d", 8).has_value(), "a dash or slash within a word is searched");
    for (const auto* refused : {u"", u"a", u"-export-csv x", u"x -export-txt", u"/ad x", u"x\u3000-exit", u"--",
            u"a\"b", u"\"-exit\"", u"a\nb", u"a\tb", u"    ", u"\\\\"})
        require(!searchArguments(refused, 8), "switches, quotes and control characters are refused");
    require(!searchArguments(std::u16string_view(u"ab\0cd", 5), 8), "a null character is refused");
    require(!searchArguments(std::u16string(everything::queryMost + 1, u'a'), 8), "too long");
    require(!searchArguments(u"ab", 0) && !searchArguments(u"ab", 9), "the limit is 1 to 8");

    const auto found = parseResults("\xEF\xBB\xBF" "C:\\docs\\report.txt\r\n"
        "Everything IPC not found.\r\n1,234 C:\\sized.txt\r\nrelative\\x\r\n\r\n"
        "\\\\server\\share\\\xE5\xA0\xB1\xE5\x91\x8A.md\nC:\\bad\xFF.txt\nD:\\folder\\", 8);
    require(found.size() == 3 && found[0].id == u"r0" && found[0].title == u"report.txt" &&
        found[0].description == u"C:\\docs" && found[0].path == u"C:\\docs\\report.txt", "whole paths are read");
    require(found[1].title == u"報告.md" && found[1].description == u"\\\\server\\share", "a share and UTF-8");
    require(found[2].id == u"r2" && found[2].title == u"folder" && found[2].path == u"D:\\folder\\", "a folder");
    require(parseResults("", 8).empty() && parseResults("\r\n\r\n", 8).empty(), "no results");
    require(parseResults("C:\\a.txt\r\r\n", 8).size() == 1 && parseResults("C:\\a.txt\r\r\n", 8)[0].path == u"C:\\a.txt",
        "a line end written as text twice");
    require(parseResults("C:\\a\tb\n", 8).empty(), "a control character within a path");

    std::string lines;
    for (int i = 0; i < 20; ++i) lines += "C:\\f" + std::to_string(i) + "\n";
    require(parseResults(lines, 100).size() == everything::resultLimit && parseResults(lines, 2).size() == 2,
        "at most eight and at most as asked");

    // 100 characters outside the basic plane: two units each.
    std::string wideName, wideFolder;
    for (int i = 0; i < 100; ++i) wideName += "\xF0\x9F\x98\x80";
    for (int i = 0; i < 90; ++i) wideFolder += "\xF0\x9F\x98\x80";
    const auto clipped = parseResults("C:\\a" + wideFolder + "\\x" + wideName, 8);
    require(clipped.size() == 1 && clipped[0].title.size() == 79 && clipped[0].title.back() == 0xDE00,
        "a title ends on a whole pair within 80 units");
    require(clipped[0].description.size() == 159 && clipped[0].description.front() == u'\u2026' &&
        clipped[0].description[1] == 0xD83D, "a description keeps its end, from a whole pair");

    const auto reordered = parseResults("C:\\a\\x\xE2\x80\xAEtxt.exe", 8);
    require(reordered.size() == 1 && reordered[0].title == u"xtxt.exe" &&
        reordered[0].path == u"C:\\a\\x\u202Etxt.exe", "shown without reordering, opened as it is named");
}

void obsStatus() {
    using obs::State;
    const auto title = obs::parseTitle(u"OBS 31.0.0 - Profile: Untitled - Scenes: 配信用");
    require(title && title->version == u"31.0.0" && title->profile == u"Untitled" && title->scenes == u"配信用",
        "the title of the window");
    const auto local = obs::parseTitle(u"OBS Studio 30.2.2 (linux) - ポータブルモード - プロファイル: A - シーン: B");
    require(local && local->version == u"30.2.2" && local->profile == u"A" && local->scenes == u"B",
        "another language and the portable mode");
    require(!obs::parseTitle(u"OBS Properties") && !obs::parseTitle(u"Notes - OBS 31") && !obs::parseTitle(u""),
        "another window");

    const auto status = obs::parseStatus(R"({"stream":{"outputActive":true,"outputDuration":61000},
        "record":{"outputActive":true,"outputPaused":false,"outputTimecode":"01:02:03.500"},"password":"ignored"})");
    require(status && status->stream.active && status->stream.milliseconds == 61000 && status->record.active &&
        status->record.milliseconds == 3723000, "duration or time code");
    auto live = obs::summarize(true, status, 4000);
    require(live.state == State::live && live.headline == u"LIVE" && live.elapsed == u"00:01:05" &&
        live.record == u"録画中 01:02:07", "streaming comes first, and time goes on since the file");

    const auto recording = obs::parseStatus(R"({"record":{"outputActive":true,"outputDuration":5000}})");
    require(recording && !recording->stream.active, "a part left out is stopped");
    require(obs::summarize(true, recording, 0).state == State::recording &&
        obs::summarize(true, recording, 0).headline == u"REC", "recording");
    const auto paused = obs::parseStatus(R"({"record":{"outputActive":true,"outputPaused":true,"outputDuration":5000}})");
    const auto held = obs::summarize(true, paused, 90000);
    require(held.state == State::paused && held.headline == u"PAUSED" && held.elapsed == u"00:00:05",
        "a paused recording does not go on");
    const auto stopped = obs::parseStatus(R"({"stream":{"outputActive":false,"outputDuration":99},
        "record":{"outputActive":false,"outputPaused":true}})");
    const auto idle = obs::summarize(true, stopped, 1000);
    require(idle.state == State::idle && idle.headline == u"IDLE" && idle.elapsed.empty() && !stopped->record.paused,
        "idle");
    require(obs::summarize(false, status, 0).state == State::notRunning &&
        obs::summarize(false, status, 0).elapsed.empty(), "a file says nothing once OBS is gone");
    require(obs::summarize(true, std::nullopt, 0).state == State::unknown, "running is not the same as idle");

    for (const char* bad : {"", "{", "[]", "{}", "null", "{\"stream\":true}",
            "{\"record\":{\"outputActive\":\"yes\"}}"})
        require(!obs::parseStatus(bad), "not a status file");
    const auto odd = obs::parseStatus(R"({"stream":{"outputActive":true,"outputDuration":-1,"outputTimecode":"x"},
        "record":{"outputActive":true,"outputDuration":1e300}})");
    require(odd && odd->stream.milliseconds == 0 && odd->record.milliseconds == 0, "impossible times are none");
    require(!obs::timecode("1:2") && !obs::timecode("00:60:00") && !obs::timecode("00::00") &&
        !obs::timecode("00:00:00:00") && obs::timecode("100:00:00") == 360000000u, "time codes");
    require(obs::clockText(0) == u"00:00:00" && obs::clockText(3599999) == u"00:59:59" &&
        obs::clockText(360000000) == u"100:00:00" && obs::clockText(~0ull) == u"1000:00:00", "HH:MM:SS");
}

// The script for OBS that writes the status file: samples/plugins/obs-status/luardex-obs-status.lua.
std::string obsScriptText() {
    std::ifstream file(LUARDEX_SOURCE_DIR "/samples/plugins/obs-status/luardex-obs-status.lua", std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// The script without its comments and with empty texts, so that only the words of Lua are left. Nothing for a
// script that has a long bracket or a text without an end, which this does not read.
std::optional<std::string> luaCode(std::string_view script) {
    std::string code;
    for (std::size_t i = 0; i < script.size();) {
        const char c = script[i];
        if (script.substr(i, 2) == "[[" || script.substr(i, 2) == "[=") return std::nullopt;
        if (script.substr(i, 2) == "--") {
            i = std::min(script.find('\n', i), script.size());
        } else if (c == '"' || c == '\'') {
            for (++i; i < script.size() && script[i] != c; ++i) {
                if (script[i] == '\n') return std::nullopt;
                if (script[i] == '\\') ++i;
            }
            if (i >= script.size()) return std::nullopt;
            ++i;
            code += "''";
        } else {
            code += c;
            ++i;
        }
    }
    return code;
}

struct LuaShape {
    int opened = 0, ended = 0;     // function, if and do; end.
    int repeated = 0, untilled = 0;
    bool brackets = true;          // Each kind closes what it opened, in order.
};
LuaShape luaShape(std::string_view code) {
    LuaShape shape;
    std::string open;
    const auto closes = [&](char with) {
        if (open.empty() || open.back() != with) shape.brackets = false;
        else open.pop_back();
    };
    const auto letter = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    };
    for (std::size_t i = 0; i < code.size();) {
        if (letter(code[i])) {
            std::size_t end = i;
            while (end < code.size() && letter(code[end])) ++end;
            const auto word = code.substr(i, end - i);
            if (word == "function" || word == "if" || word == "do") ++shape.opened;
            else if (word == "end") ++shape.ended;
            else if (word == "repeat") ++shape.repeated;
            else if (word == "until") ++shape.untilled;
            i = end;
            continue;
        }
        if (code[i] == '(' || code[i] == '{' || code[i] == '[') open += code[i];
        else if (code[i] == ')') closes('(');
        else if (code[i] == '}') closes('{');
        else if (code[i] == ']') closes('[');
        ++i;
    }
    if (!open.empty()) shape.brackets = false;
    return shape;
}

// What string.format of Lua makes of the line, for the two kinds of place it has.
std::optional<std::string> filled(std::string_view format, bool stream, std::uint64_t streamed, bool record,
    bool paused, std::uint64_t recorded) {
    const char* words[]{stream ? "true" : "false", record ? "true" : "false", paused ? "true" : "false"};
    const std::uint64_t numbers[]{streamed, recorded};
    std::size_t word = 0, number = 0;
    std::string text;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%') {
            text += format[i];
            continue;
        }
        const char kind = ++i < format.size() ? format[i] : '\0';
        if (kind == 's' && word < std::size(words)) text += words[word++];
        else if (kind == 'd' && number < std::size(numbers)) text += std::to_string(numbers[number++]);
        else return std::nullopt;
    }
    if (word != std::size(words) || number != std::size(numbers)) return std::nullopt;
    return text;
}

void obsScript() {
    using obs::State;
    const auto script = obsScriptText();
    require(!script.empty(), "the script for OBS is there");

    // The line that the script gives to string.format.
    const std::string_view named = "local STATUS_FORMAT = '";
    const auto from = script.find(named);
    require(from != std::string::npos && script.find(named, from + 1) == std::string::npos, "one line has the format");
    const auto begin = from + named.size(), end = script.find_first_of("'\n", begin);
    require(end != std::string::npos && script[end] == '\'', "the format is one text on one line");
    const std::string_view format(script.data() + begin, end - begin);
    require(format.find('\\') == std::string_view::npos, "the format is written as it is");

    const auto text = [&](bool stream, std::uint64_t streamed, bool record, bool paused, std::uint64_t recorded) {
        const auto made = filled(format, stream, streamed, record, paused, recorded);
        require(made.has_value(), "the format has the five places that the script fills");
        return *made;
    };
    require(text(true, 61000, true, false, 5000) == R"({"stream":{"outputActive":true,"outputDuration":61000},)"
        R"("record":{"outputActive":true,"outputPaused":false,"outputDuration":5000}})",
        "the script writes the file that the plugin describes");

    const auto read = [&](bool stream, std::uint64_t streamed, bool record, bool paused, std::uint64_t recorded) {
        const auto status = obs::parseStatus(text(stream, streamed, record, paused, recorded));
        require(status.has_value(), "what the script writes is a status file");
        require(status->stream.active == stream && status->record.active == record &&
            status->record.paused == (record && paused) && status->stream.milliseconds == (stream ? streamed : 0) &&
            status->record.milliseconds == (record ? recorded : 0), "each value arrives");
        return obs::summarize(true, status, 0);
    };
    const auto live = read(true, 61000, true, false, 5000);
    require(live.state == State::live && live.headline == u"LIVE" && live.elapsed == u"00:01:01" &&
        live.record == u"録画中 00:00:05", "LIVE from the script");
    const auto recording = read(false, 0, true, false, 3723000);
    require(recording.state == State::recording && recording.headline == u"REC" && recording.elapsed == u"01:02:03" &&
        recording.stream == u"配信は停止中", "REC from the script");
    const auto paused = read(false, 0, true, true, 5000);
    require(paused.state == State::paused && paused.headline == u"PAUSED" && paused.elapsed == u"00:00:05",
        "PAUSED from the script");
    const auto idle = read(false, 0, false, false, 0);
    require(idle.state == State::idle && idle.headline == u"IDLE" && idle.elapsed.empty(), "IDLE from the script");
    require(read(false, 0, false, true, 0).state == State::idle, "a pause without a recording is idle");
    require(read(true, obs::longest, false, false, 0).elapsed == u"1000:00:00", "the longest time");

    // No Lua is run here: only that its blocks and brackets are closed, and that it uses what it is there for.
    const auto code = luaCode(script);
    require(code.has_value(), "the script has no long bracket and no open text");
    const auto shape = luaShape(*code);
    require(shape.opened > 0 && shape.opened == shape.ended && shape.repeated == shape.untilled && shape.brackets,
        "every block and bracket of the script is closed");
    require(luaShape("function a() if b then c() end").opened == 2 && luaShape("function a() if b then c() end").ended == 1 &&
        !luaShape("a(b]").brackets && !luaShape("a(b").brackets && luaShape("for i=1,2 do a[i]={} end").brackets &&
        luaCode("a='--' -- b\nc=\"\\\"d\"").value_or("") == "a='' \nc=''" && !luaCode("a='b").has_value() &&
        !luaCode("a=[[b]]").has_value(), "that check finds what is left open");
    for (const char* used : {"obslua", "obs_frontend_add_event_callback", "obs_frontend_remove_event_callback",
            "obs_frontend_streaming_active", "obs_frontend_recording_active", "obs_frontend_recording_paused",
            "obs_frontend_get_streaming_output", "obs_frontend_get_recording_output", "obs_output_release",
            "obs_output_get_total_frames", "timer_add", "timer_remove", "script_load", "script_unload",
            "script_properties", "script_description", "os.rename", "os.remove"})
        require(code->find(used) != std::string::npos, "the script uses what it is there for");
    // Where main.cpp looks when the setting is empty: status.json in the folder that the application gives.
    require(script.find(R"(local DEFAULT_FILE = "\\DesktopExtension\\plugin-data\\io.github.luardex.obs-status\\status.json")") !=
        std::string::npos && script.find(R"(os.getenv("LOCALAPPDATA"))") != std::string::npos,
        "the usual place is that of the plugin");
}
}

int main() {
    json();
    workspaceState();
    everythingSearch();
    obsStatus();
    obsScript();
}
