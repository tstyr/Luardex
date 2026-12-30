// The parsers of the three bridge samples (workspace-bridge, everything-search, obs-status) without the programs
// they read from. All the input here is made up.
#include "../../samples/plugins/everything-search/everything.h"
#include "../../samples/plugins/obs-status/obs.h"
#include "../../samples/plugins/workspace-bridge/state.h"

#include <cstdio>
#include <cstdlib>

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
}

int main() {
    json();
    workspaceState();
    everythingSearch();
    obsStatus();
}
