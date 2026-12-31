// Manifest, protocol and process-host checks. Arguments: test plugin, hello sample, counter sample,
// the samples folder and a scratch folder.
#include "../sdk/cpp/luardex_plugin.h"
#include <sstream>
#include "plugins/plugin_manager.h"
#include "plugins/plugin_reason.h"
#include "plugins/widget_idle.h"
#include "services/weather.h"
#include "core/data_profile.h"
#include "luardex_version.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <string_view>

using namespace dx;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

namespace {
void require(bool value, const std::string& message) {
    if (value) return;
    std::fprintf(stderr, "plugins: %s\n", message.c_str());
    std::exit(1);
}
std::wstring hostVersion(int major, int minor, int patch, int build) {
    return std::to_wstring(major) + L'.' + std::to_wstring(minor) + L'.' +
        std::to_wstring(patch) + L'.' + std::to_wstring(build);
}
void write(const fs::path& path, std::string_view bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    require(output.good(), "could not write a fixture");
}
std::string manifest(std::string_view id = "test.plugin.one", std::string_view entry = "plugin.exe",
    std::string_view extra = "") {
    return "{\"manifestVersion\":1,\"apiVersion\":0,\"name\":\"Test\",\"version\":\"1.2.3\",\"id\":\"" +
        std::string(id) + "\",\"entry\":\"" + std::string(entry) + "\",\"contributes\":[\"topbar\"]" +
        std::string(extra) + "}";
}

void checkManifests(const fs::path& folder) {
    fs::create_directories(folder);
    write(folder / "plugin.exe", "x");
    const auto good = parsePluginManifest(manifest(), folder);
    require(good.manifest && good.error.empty(), "a valid manifest was refused");
    require(good.manifest->id == L"test.plugin.one" && good.manifest->offers(L"topbar") &&
        !good.manifest->offers(L"widget") && !good.manifest->has(L"events:theme"), "manifest fields");
    require(parsePluginManifest("\xEF\xBB\xBF" + manifest(), folder).manifest.has_value(), "a BOM was refused");

    require(describePluginDeclaration(*good.manifest) == L"表示先: トップバー\n受け取る通知: なし\n個別設定: なし",
        "what a minimal manifest asks to be approved");
    auto full = *good.manifest;
    full.contributes = {L"topbar", L"widget"};
    full.permissions = {L"events:theme", L"events:media", L"events:window"};
    full.settings.emplace();
    require(describePluginDeclaration(full) ==
        L"表示先: トップバー、ウィジェット（このバージョンでは表示しません）\n"
        L"受け取る通知: テーマの変更、再生中のメディア（状態、曲名、演者がこのプラグインに渡ります）、前面のアプリ（実行ファイル名だけがこのプラグインに渡ります）\n"
        L"個別設定: あり", "every declared value is named for the user");

    { // A preview is kept to be looked at later. It is no part of what is approved, and a wrong one refuses nothing.
        const auto shown = parsePluginManifest(manifest("test.plugin.one", "plugin.exe",
            R"(,"preview":{"view":{"type":"text","text":"a"}})"), folder);
        require(shown.manifest && shown.manifest->preview.find(L"\"view\"") != std::wstring::npos &&
            good.manifest->preview.empty(), "the preview is kept");
        require(describePluginDeclaration(*shown.manifest) == describePluginDeclaration(*good.manifest),
            "a preview is not asked about");
        require(parsePluginManifest(manifest("test.plugin.one", "plugin.exe", R"(,"preview":7)"), folder).manifest.has_value(),
            "a wrong preview keeps the plugin from running");
    }
    { // Each permission says what it hands over, as a name for a switch and the details under it.
        std::vector<std::wstring> permissions{L"launcher:query"};
        for (const auto& kind : pluginEventKinds()) permissions.emplace_back(kind.permission);
        for (const auto& permission : permissions) {
            const auto told = describePluginPermission(permission);
            auto declared = *good.manifest;
            declared.permissions = {permission};
            const auto whole = told.detail.empty() ? told.name : told.name + L"（" + told.detail + L"）";
            require(!told.name.empty() && told.name != permission && told.name.find(L'（') == std::wstring::npos &&
                describePluginDeclaration(declared).find(whole) != std::wstring::npos,
                "a permission is named as in the confirmation");
        }
    }

    const auto refused = [&](const std::string& json, const char* what) {
        const auto result = parsePluginManifest(json, folder);
        require(!result.manifest && !result.error.empty(), std::string("accepted: ") + what);
    };
    refused("", "nothing");
    refused("[1]", "a list");
    refused("{\"manifestVersion\":2}", "a newer manifest");
    refused(manifest() + std::string(pluginManifestBytes, ' '), "a huge file");
    refused(manifest("test.plugin.one\xff"), "invalid UTF-8");
    for (const auto* id : {"one", "Upper.case", "test..twice", ".test.a", "test.-a", "test.a-", "test.a b"})
        refused(manifest(id), id);
    for (const auto* entry : {"C:/Windows/System32/cmd.exe", "/plugin.exe", "../plugin.exe", "sub/../../x.exe",
             "plugin.dll", "plugin.exe:stream.exe", "missing.exe", ""})
        refused(manifest("test.plugin.one", entry), entry);
    refused(manifest("test.plugin.one", "plugin.exe", ",\"permissions\":[\"files:read\"]"), "an unknown permission");
    refused(manifest("test.plugin.one", "plugin.exe", ",\"permissions\":\"events:theme\""), "a permission text");
    std::string other = manifest();
    other.replace(other.find("\"apiVersion\":0"), 14, "\"apiVersion\":1");
    refused(other, "a newer API");
    other = manifest();
    other.replace(other.find("1.2.3"), 5, "1.2");
    refused(other, "a two-part version");

    const auto root = folder / "discover";
    for (const auto* name : {"a", "b", "c"}) fs::create_directories(root / name);
    for (const auto* name : {"a", "b"}) {
        write(root / name / "plugin.exe", "x");
        write(root / name / "plugin.json", manifest("test.same.id"));
    }
    const auto found = discoverPlugins(root);
    require(found.size() == 3 && !found[0].manifest && !found[1].manifest && !found[2].manifest,
        "discovery: neither folder of a repeated id runs, nor one without a manifest");
    fs::remove_all(root / "b");
    const auto single = discoverPlugins(root);
    require(single.size() == 2 && single[0].manifest && !single[1].manifest,
        "discovery: the id is usable again once one folder has it");
    require(discoverPlugins(folder / "nowhere").empty(), "a missing plugin folder is empty");
}

void checkProtocol() {
    using Kind = PluginMessage::Kind;
    const auto kind = [](std::string_view line, Kind expected) {
        const auto message = parsePluginMessage(line);
        return message && message->kind == expected;
    };
    require(kind(R"({"jsonrpc":"2.0","id":1,"result":{}})", Kind::response), "response");
    require(kind(R"({"jsonrpc":"2.0","id":1,"error":{"code":1,"message":"Failure"}})", Kind::failure), "failure");
    require(kind(R"({"jsonrpc":"2.0","method":"log","params":{}})", Kind::notification), "notification");
    require(kind(R"({"jsonrpc":"2.0","id":7,"method":"x"})", Kind::request), "request");
    for (const auto* line : {"", "x", "[]", R"({"id":1,"result":{}})", R"({"jsonrpc":"2.0"})",
             R"({"jsonrpc":"2.0","id":1,"result":3})", R"({"jsonrpc":"2.0","method":5})"})
        require(!parsePluginMessage(line), std::string("accepted: ") + line);
    require(!parsePluginMessage(std::string(pluginLineBytes + 1, ' ')), "an oversized line");
    require(!pluginJsonTooDeep(R"({"a":"[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[\"{{"})"), "brackets inside text");
    require(pluginJsonTooDeep(std::string(pluginJsonDepth + 1, '[')), "deep nesting");
    parsePluginMessage(R"({"jsonrpc":"2.0","id":1,"result":{"v":1e999}})"); // Must return, not throw.

    const auto items = [](const wchar_t* json) {
        std::wstring error;
        return parsePluginItems(JsonObject::Parse(json), error);
    };
    const auto all = items(LR"({"items":[{"type":"text","text":"a","color":"#10A0ff"},
        {"type":"icon","glyph":"\uE700"},{"type":"number","value":2.5,"unit":"%"},
        {"type":"button","id":"go.now","label":"Go"}]})");
    require(all && all->size() == 4 && (*all)[0].color == RGB(0x10, 0xa0, 0xff) && (*all)[2].value == 2.5 &&
        (*all)[3].id == L"go.now", "the four item types");
    // A button may have a glyph before its label and a colour. On any other item a glyph is passed over, as an
    // unknown key is.
    const auto marked = items(LR"({"items":[
        {"type":"button","id":"open","label":"42%","glyph":"\uE99A","color":"#E05A5A","panel":"usage"},
        {"type":"button","id":"plain","label":"Plain"},{"type":"text","text":"a","glyph":"A"},
        {"type":"button","id":"low","label":"a","glyph":"\uE000"},{"type":"button","id":"high","label":"b","glyph":"\uF8FF"}]})");
    require(marked && (*marked)[0].glyph == 0xE99A && (*marked)[0].color == RGB(0xE0, 0x5A, 0x5A) &&
        (*marked)[0].panel == L"usage" && (*marked)[0].text == L"42%" && (*marked)[1].glyph == 0 && !(*marked)[1].color &&
        (*marked)[2].glyph == 0 && (*marked)[3].glyph == 0xE000 && (*marked)[4].glyph == 0xF8FF,
        "a button with a glyph and a colour");
    // What the SDK writes for such a button is what the host reads.
    {
        luardex::Items written;
        written.panelButton(L"open", L"42%", L"usage", L'\uE99A', L"#E05A5A").button(L"go", L"Go", L'\uE72C').button(L"old", L"Old");
        JsonObject result;
        result.SetNamedValue(L"items", written.list());
        std::wstring error;
        const auto read = parsePluginItems(result, error);
        require(read && *read == std::vector<PluginItem>{(*marked)[0],
            PluginItem{.type = PluginItemType::button, .text = L"Go", .id = L"go", .glyph = 0xE72C},
            PluginItem{.type = PluginItemType::button, .text = L"Old", .id = L"old"}}, "the SDK writes a button with a glyph");
        require(!written.list().GetObjectAt(2).HasKey(L"glyph") && !written.list().GetObjectAt(2).HasKey(L"color"),
            "a button without a glyph is written as before");
        for (const auto& wrong : std::vector<std::function<void(luardex::Items&)>>{
                 [](luardex::Items& list) { list.button(L"a", L"b", L'A'); },
                 [](luardex::Items& list) { list.button(L"a", L"b", wchar_t{0xDFFF}); },
                 [](luardex::Items& list) { list.button(L"a", L"b", wchar_t{0xF900}); },
                 [](luardex::Items& list) { list.button(L"a", L"b", 0, L"red"); },
                 [](luardex::Items& list) { list.button(L"a", L"b", L'\uE99A', L"#12345"); },
                 [](luardex::Items& list) { list.panelButton(L"a", L"b", L"c", L'\uE99A', L"#GGGGGG"); },
                 [](luardex::Items& list) { list.panelButton(L"a", L"b", L"c", wchar_t{0xDFFF}); }}) {
            luardex::Items list;
            bool refused = false;
            try {
                wrong(list);
            } catch (const std::invalid_argument&) {
                refused = true;
            }
            require(refused && list.list().Size() == 0, "the SDK refuses an invalid glyph or colour and adds nothing");
        }
    }
    for (const auto* json : {LR"({})", LR"({"items":{}})", LR"({"items":[1]})", LR"({"items":[{"type":"image"}]})",
             LR"({"items":[{"type":"text","text":""}]})", LR"({"items":[{"type":"text","text":"a","color":"red"}]})",
             LR"({"items":[{"type":"icon","glyph":"A"}]})", LR"({"items":[{"type":"number","value":"2"}]})",
             LR"({"items":[{"type":"button","id":"Bad Id","label":"x"}]})",
             LR"({"items":[{"type":"button","id":"a","label":"b","glyph":"A"}]})",
             LR"({"items":[{"type":"button","id":"a","label":"b","glyph":""}]})",
             LR"({"items":[{"type":"button","id":"a","label":"b","glyph":"\uE700\uE701"}]})",
             LR"({"items":[{"type":"button","id":"a","label":"b","glyph":"\uF900"}]})",
             LR"({"items":[{"type":"button","id":"a","label":"b","glyph":57344}]})",
             LR"({"items":[{"type":"button","id":"a","label":"b","glyph":"\uE99A","color":"#12345"}]})",
             LR"({"items":[{"type":"button","id":"a","label":"b","color":"#GGGGGG"}]})",
             LR"({"items":[{"type":"text","text":"a\nb"}]})",
             LR"({"items":[{},{},{},{},{},{},{},{},{}]})"})
        require(!items(json), "an invalid item list was accepted");
}

void checkWireFixtures(const fs::path& folder) {
    for (bool valid : {true, false}) {
        std::ifstream input(folder / (valid ? L"valid.jsonl" : L"invalid.jsonl"), std::ios::binary);
        require(input.is_open(), "wire fixture missing");
        unsigned count = 0;
        for (std::string line; std::getline(input, line); ++count) {
            const auto parsed = parsePluginMessage(line);
            require(parsed.has_value() == valid && luardex::wire::parse(line).has_value() == valid,
                "wire fixture row " + std::to_string(count + 1));
            if (parsed && parsed->kind == PluginMessage::Kind::response && parsed->body.HasKey(L"items")) {
                std::wstring error;
                require(parsePluginItems(parsed->body, error).has_value(), "wire render fixture");
            }
        }
        require(count > 0, "wire fixture was empty");
    }
    const std::string prefix = R"({"jsonrpc":"2.0","method":"unknown","params":{"text":")";
    const std::string suffix = R"("}})";
    const auto boundary = prefix + std::string(pluginLineBytes - prefix.size() - suffix.size(), 'a') + suffix;
    require(parsePluginMessage(boundary + "\r") && !parsePluginMessage(boundary + " "), "wire frame byte boundary");
    require(!parsePluginMessage(prefix + "\xc0\xaf" + suffix), "invalid UTF-8");
    require(!parsePluginMessage("\xef\xbb\xbf" + boundary), "wire BOM");
    std::wstring supplementary;
    for (int index = 0; index < 64; ++index) supplementary += L"\U0001F44B";
    JsonObject text, result;
    winrt::Windows::Data::Json::JsonArray items;
    text.SetNamedValue(L"type", JsonValue::CreateStringValue(L"text"));
    items.Append(text);
    result.SetNamedValue(L"items", items);
    std::wstring error;
    text.SetNamedValue(L"text", JsonValue::CreateStringValue(supplementary));
    require(parsePluginItems(result, error).has_value(), "supplementary UTF-16 boundary");
    text.SetNamedValue(L"text", JsonValue::CreateStringValue(supplementary + L"x"));
    require(!parsePluginItems(result, error), "supplementary UTF-16 overflow");
}

void checkSdkTranscript(const fs::path& folder) {
    std::ifstream fixture(folder / L"valid.jsonl", std::ios::binary);
    std::stringstream input, output;
    input << R"({"jsonrpc":"2.0","id":20,"method":"render","params":{"target":"topbar"}})" << '\n'
        << R"({"jsonrpc":"2.0","id":21,"method":"initialize","params":{"apiVersion":1,"id":"test.sdk"}})" << '\n'
        << R"({"jsonrpc":"2.0","method":"action","id":"invalid","params":{"id":"greet"}})" << '\n';
    std::string shutdown;
    for(std::string line;std::getline(fixture,line);){
        const auto message=parsePluginMessage(line);
        if(!message)continue;
        if(message->kind==PluginMessage::Kind::request||message->kind==PluginMessage::Kind::notification){
            if(message->method==L"shutdown")shutdown=line;
            else input<<line<<'\n';
        }
    }
    input<<shutdown<<'\n';
    bool greeted=false;
    luardex::Plugin plugin;
    plugin.render=[&](std::wstring_view target){
        luardex::Items items;
        if(target==L"widget")return items.number(2);
        return items.text(greeted?L"Changed":L"Hello");
    };
    plugin.action=[&](std::wstring_view id){
        if(id==L"greet"){
            greeted=true;
            luardex::invalidate();
        }
    };
    const auto tied=std::cin.tie();
    auto* originalInput=std::cin.rdbuf(input.rdbuf());
    auto* originalOutput=std::cout.rdbuf(output.rdbuf());
    const auto exit=luardex::run(plugin);
    std::cin.rdbuf(originalInput);
    std::cout.rdbuf(originalOutput);
    std::cin.tie(tied);
    require(exit==0&&greeted,"SDK served the independent transcript");
    std::vector<int> responses;
    std::vector<std::wstring> captions;
    int notifications=0;
    for(std::string line;std::getline(output,line);){
        const auto message=parsePluginMessage(line);
        require(message.has_value(),"SDK output passed shared envelope validation");
        if(message->kind==PluginMessage::Kind::notification){
            require(message->method==L"invalidate","unexpected SDK notification");
            ++notifications;
        }else if(message->kind==PluginMessage::Kind::failure){
            require(message->body.GetNamedNumber(L"code")== (message->id==6?-32601:-32602),
                "SDK request rejection code");
            responses.push_back(-message->id);
        }else{
            responses.push_back(message->id);
            if(message->id==2||message->id==3)
                captions.emplace_back(message->body.GetNamedArray(L"items").GetObjectAt(0).GetNamedString(L"text"));
        }
    }
    require(responses==std::vector<int>{-20,-21,1,2,3,4,-6}&&notifications==1&&
        captions==std::vector<std::wstring>{L"Hello",L"Changed"},"SDK transcript replies and notification handling");
}


// What a plugin of the current SDK answers to the recorded messages about the parts of SDK 0.10: the views it builds
// read as the recorded ones do, and what is typed and the room of a widget reach it.
void checkViewPartsFixture(const fs::path& folder) {
    std::ifstream fixture(folder / L"view-parts.jsonl", std::ios::binary);
    require(fixture.is_open(), "view parts fixture missing");
    std::stringstream input, output;
    std::map<int, ViewNode> recorded;
    const auto viewOf = [](const PluginMessage& message) {
        std::wstring error;
        auto view = parsePluginView(message.body, error);
        require(view.has_value(), "a view of the fixture or the SDK: " + winrt::to_string(error));
        return std::move(*view);
    };
    for (std::string line; std::getline(fixture, line);) {
        const auto message = parsePluginMessage(line);
        require(message.has_value(), "view parts fixture line");
        if (message->kind != PluginMessage::Kind::response) input << line << '\n';
        else if (message->body.HasKey(L"view")) recorded.emplace(message->id, viewOf(*message));
    }
    std::vector<luardex::Input> inputs;
    std::vector<std::wstring> pressed;
    bool offered = false;
    luardex::Plugin plugin;
    plugin.connected = [&](const luardex::Host& host) {
        offered = host.has(L"view-image") && host.has(L"view-field") && host.has(L"view-grid") &&
            host.has(L"view-chart") && host.has(L"widget-size");
    };
    plugin.action = [&](std::wstring_view id) { pressed.emplace_back(id); };
    plugin.input = [&](const luardex::Input& used) { inputs.push_back(used); };
    plugin.widget = [&](std::wstring_view, const JsonObject&) {
        luardex::View view;
        const auto room = luardex::widgetSize();
        if (room) view.text(std::to_wstring(room->width) + L" x " + std::to_wstring(room->height))
            .image(L"media.artwork", 96, L"アルバムアート").field(L"entry", L"新しい項目", L"牛乳", L"入力して Enter", true)
            .grid(7, {{L""}, {L"1", L"accent", true}, {L"2", L"danger"}}).chart({0, 0.5, 1}, L"CPU", L"#20C060", 64);
        else view.text(L"no size").image().field(L"entry", L"新しい項目").grid(1, {}).chart({0.25, 0.75});
        return view;
    };
    const auto lines = input.str();
    const auto play = [&] {
        input.clear();
        input.str(lines);
        const auto tied = std::cin.tie();
        auto* originalInput = std::cin.rdbuf(input.rdbuf());
        auto* originalOutput = std::cout.rdbuf(output.rdbuf());
        const auto exit = luardex::run(plugin);
        std::cin.rdbuf(originalInput);
        std::cout.rdbuf(originalOutput);
        std::cin.tie(tied);
        require(exit == 0, "the SDK served the view parts fixture");
    };
    play();
    require(offered && !luardex::widgetSize(), "the names of the features, and no size outside the callback");
    size_t views = 0;
    for (std::string line; std::getline(output, line);) {
        const auto message = parsePluginMessage(line);
        require(message && message->kind == PluginMessage::Kind::response, "an answer to the view parts fixture");
        if (!message->body.HasKey(L"view")) continue;
        require(recorded.at(message->id) == viewOf(*message), "the view of the SDK against the recorded one");
        ++views;
    }
    require(views == 2 && recorded.size() == 2, "both views were answered");
    require(inputs.size() == 2 && inputs[0].id == L"entry" && inputs[0].widget == L"board" && inputs[0].text == L"牛" &&
        !inputs[0].committed && inputs[1].text == L"" && inputs[1].committed && !inputs[1].number && !inputs[1].on &&
        pressed.empty(), "text reaches input()");
    plugin.input = nullptr; // Without it action() has the ids of buttons only, not of a field.
    output.clear();
    output.str(std::string{});
    play();
    require(pressed.empty(), "text is not taken for a pressed button");
}


struct Fixture {
    fs::path testPlugin, scratch;
    PluginManifest make(const std::string& mode) const {
        const auto folder = scratch / mode;
        fs::create_directories(folder);
        fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
        write(folder / "mode.txt", mode);
        write(folder / "plugin.json", manifest("test.plugin.one", "plugin.exe", ",\"permissions\":[\"events:window\"]"));
        auto loaded = loadPluginManifest(folder);
        require(loaded.manifest.has_value(), "fixture manifest");
        return *loaded.manifest;
    }
};
PluginLimits quick() {
    PluginLimits limits;
    limits.startMs = 5000; // A first start can be slow under a virus scanner.
    limits.requestMs = 1500;
    limits.stopMs = 300;
    limits.restart = false; // A failure stays to be looked at; plugin-recovery checks the restarts.
    return limits;
}
bool gone(DWORD pid, DWORD wait = 3000) {
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process) return true;
    const bool ended = WaitForSingleObject(process, wait) == WAIT_OBJECT_0;
    CloseHandle(process);
    return ended;
}
// Longer than a start and an answer may take together with quick(): a use can begin with starting the program.
// Shorter than the 12 s that checkIndependent gives its slow plugin, which must not hold up the others.
template <class Done> bool eventually(Done done) {
    const auto until = GetTickCount64() + 10000;
    while (!done()) {
        if (GetTickCount64() >= until) return false;
        Sleep(10);
    }
    return true;
}

void checkWellBehaved(const Fixture& fixture) {
    PluginProcess plugin(fixture.make("ok"), quick());
    require(plugin.start() && plugin.running(), "start");
    const auto items = plugin.render(L"topbar");
    require(items && items->size() == 1 && (*items)[0].text == L"ok", "render");
    require(!plugin.render(L"widget") && plugin.running(), "a target the manifest does not list is not asked for");
    require(plugin.sendEvent(L"window.changed", JsonObject{}), "a permitted event");
    require(!plugin.sendEvent(L"theme.changed", JsonObject{}) && !plugin.sendEvent(L"window", JsonObject{}),
        "events without permission are not sent");
    const DWORD pid = plugin.processId();
    plugin.stop();
    require(!plugin.running() && gone(pid) && plugin.error().empty(), "stop");
    require(!plugin.render(L"topbar") && !plugin.start() && plugin.processId() == pid,
        "a stopped plugin is not launched again");

    PluginProcess asks(fixture.make("asks"), quick());
    require(asks.start() && asks.render(L"topbar") && asks.running(), "a request from the plugin is declined");
}

// What the app shows for a failure: a known one in Japanese alone, the rest with the author's words behind it.
void explained(const PluginProcess& plugin, const wchar_t* known, const std::string& mode) {
    const auto reason = plugin.error();
    const auto shown = describePluginReason(reason);
    const bool words = shown.find(reason) != std::wstring::npos;
    require(shown != reason && (known ? shown == known : words), "the reason shown for " + mode);
}
void checkReasons() {
    for (const auto* reason : {L"", L"再承認が必要です。オフにしてからオンにしてください。"})
        require(describePluginReason(reason) == reason, "a reason for the user was changed");
    require(describePluginReason(L"invalid id") == L"プラグインに誤りがあります（invalid id）" &&
        describePluginReason(L"the plugin could not be started (error 5)") == L"起動できませんでした（the plugin could not be started (error 5)）",
        "an author's reason lost its words");
    require(describePluginReason(L"unsupported apiVersion") == L"この版の Luardex に対応していません。",
        "a plugin for another version is not the author's mistake");
    require(describePluginReason(L"plugin.json がありません。") == L"plugin.json がありません。" &&
        describePluginReason(L"invalid panel view: unknown view type: 表") ==
            L"プラグインに誤りがあります（invalid panel view: unknown view type: 表）", "words of the plugin's own decided the language");
}
void checkFailures(const Fixture& fixture) {
    checkReasons();
    {
        PluginProcess plugin(fixture.make("render-error"), quick());
        require(plugin.start() && !plugin.render(L"topbar") && plugin.errorCode() == PluginError::rpc &&
            plugin.errorPhase() == L"render" && plugin.error().find(L"-32001") != std::wstring::npos, "render RPC error");
    }
    for (const auto* mode : {"crash", "wrong-api", "init-error", "init-type"}) {
        PluginProcess plugin(fixture.make(mode), quick());
        require(!plugin.start() && !plugin.error().empty(), std::string("started: ") + mode);
        const std::string which = mode;
        if (which == "crash") explained(plugin, L"プラグインのプログラムが終了しました。", which);
        else if (which == "wrong-api" || which == "init-type") explained(plugin, L"この版の Luardex に対応していません。", which);
        else explained(plugin, nullptr, which);
        require(eventually([&] { return !plugin.running(); }), std::string("still running: ") + mode);
    }
    {
        // Nesting past the limit and a number that does not fit end the plugin, not the host.
        PluginProcess deep(fixture.make("deep"), quick());
        require(deep.start() && !deep.render(L"topbar") && !deep.error().empty(), "deep nesting from a plugin");
    }
    {
        PluginProcess plugin(fixture.make("leak-output"), quick());
        SetEnvironmentVariableW(L"LUARDEX_TEST_HOST_PID", std::to_wstring(GetCurrentProcessId()).c_str());
        require(plugin.start(), "leak-output start");
        const auto lines = plugin.takeLog();
        require(lines.size() == 1, "the plugin copied its output pipe into the host");
        const ULONGLONG before = ticks();
        plugin.stop(); // Would never return if the reader were simply joined.
        require(ticks() - before < 5000, "stop with a pipe end held elsewhere");
        CloseHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(std::wcstoull(lines[0].c_str(), nullptr, 10))));
    }
    for (const auto* mode : {"exit-mid", "hang", "garbage", "long-line", "bad-id", "bad-items", "huge-number", "chatty"}) {
        PluginProcess plugin(fixture.make(mode), quick());
        require(plugin.start(), std::string("start: ") + mode);
        const DWORD pid = plugin.processId();
        const ULONGLONG before = ticks();
        require(!plugin.render(L"topbar") && !plugin.error().empty(), std::string("rendered: ") + mode);
        const std::string which = mode;
        if (which == "exit-mid") explained(plugin, L"プラグインのプログラムが終了しました。", which);
        else if (which == "hang") explained(plugin, L"時間内に応答がありませんでした。", which);
        else if (which == "garbage" || which == "bad-id" || which == "bad-items") explained(plugin, nullptr, which);
        require(ticks() - before < 5000, std::string("the host waited too long: ") + mode);
        require(gone(pid), std::string("still running: ") + mode);
    }
    {
        PluginProcess plugin(fixture.make("flood"), quick());
        require(plugin.start() && plugin.sendAction(L"go"), "flood start");
        require(eventually([&] { return !plugin.running(); }) && !plugin.error().empty(), "a flood is ended");
        explained(plugin, L"送る量が多すぎるため止めました。", "flood");
    }
    {
        PluginProcess plugin(fixture.make("deaf"), quick());
        require(plugin.start(), "deaf start");
        JsonObject data;
        data.SetNamedValue(L"padding", JsonValue::CreateStringValue(winrt::hstring(std::wstring(2000, L'x'))));
        const ULONGLONG before = ticks();
        for (int i = 0; i < 200 && plugin.sendEvent(L"window.changed", data); ++i) {}
        require(ticks() - before < 5000 && !plugin.error().empty(), "writing to a plugin that stopped reading");
        explained(plugin, L"受け取りが追いつかないため止めました。", "deaf");
    }
    {
        PluginProcess plugin(fixture.make("ignore-shutdown"), quick());
        require(plugin.start(), "ignore-shutdown start");
        const DWORD pid = plugin.processId();
        plugin.stop();
        require(gone(pid), "a plugin that ignores shutdown is ended");
    }
    {
        PluginProcess plugin(fixture.make("child"), quick());
        require(plugin.start() && plugin.render(L"topbar"), "child start");
        const auto lines = plugin.takeLog();
        require(lines.size() == 1, "the log line");
        const DWORD grandchild = std::wcstoul(lines[0].c_str(), nullptr, 10);
        require(grandchild != 0 && !gone(grandchild, 0), "the plugin started a process");
        plugin.stop();
        require(gone(grandchild), "what the plugin started ends with it");
    }
}

PluginManifest sample(const fs::path& samples, const fs::path& scratch, const wchar_t* name, const fs::path& program) {
    const auto folder = scratch / name;
    fs::create_directories(folder);
    fs::copy_file(program, folder / program.filename(), fs::copy_options::overwrite_existing);
    fs::copy_file(samples / name / L"plugin.json", folder / L"plugin.json", fs::copy_options::overwrite_existing);
    auto loaded = loadPluginManifest(folder);
    require(loaded.manifest.has_value(), "a sample manifest was refused");
    return *loaded.manifest;
}

void checkSamples(const fs::path& samples, const fs::path& scratch, const fs::path& hello, const fs::path& counter) {
    PluginProcess greeting(sample(samples, scratch, L"hello", hello), quick());
    require(greeting.start(), "hello start");
    const auto first = greeting.render(L"topbar");
    require(first && first->size() == 3 && (*first)[1].text == L"Hello", "hello render");
    require(greeting.sendAction(L"greet") && eventually([&] { return greeting.takeInvalidated(); }), "hello action");
    const auto second = greeting.render(L"topbar");
    require(second && (*second)[1].text == L"こんにちは", "hello after the button");

    // The old form of widget, with items and no "widgets", still has nowhere to be shown.
    const auto counted = sample(samples, scratch, L"counter", counter);
    require(!pluginRunnable(counted), "the old widget sample stays without a place");
    PluginProcess widget(counted, quick());
    require(widget.start(), "counter start");
    JsonObject theme;
    theme.SetNamedValue(L"light", JsonValue::CreateBooleanValue(true));
    require(widget.sendEvent(L"theme.changed", theme), "counter event");
    require(!widget.sendEvent(L"media.changed", JsonObject{}), "an event without permission");
    widget.withhold({L"events:theme"});
    require(!widget.sendEvent(L"theme.changed", theme), "a stopped permission is not sent, whatever is declared");
    widget.withhold({});
    require(widget.sendEvent(L"theme.changed", theme), "and is sent again once allowed");
    require(widget.sendAction(L"add") && widget.sendAction(L"add"), "counter actions");
    const auto items = widget.render(L"widget");
    require(items && items->size() == 4 && (*items)[0].text == L"light theme" && (*items)[1].value == 2, "counter render");
}
}

void checkLogBudget() {
    using Verdict = PluginLogBudget::Verdict;
    PluginLogBudget budget;
    for (unsigned line = 0; line < pluginLogLines; ++line) require(budget.admit(1000) == Verdict::keep, "a line within the budget");
    require(budget.admit(1000) == Verdict::note, "the first line over the budget is replaced by a note");
    require(budget.admit(60999) == Verdict::drop, "later lines in the same minute are dropped");
    require(budget.admit(61000) == Verdict::keep, "the next minute starts again");
}

// What a plugin logs reaches the application as single lines, also when the plugin then fails.
void checkManagerLog(const fs::path& testPlugin, const fs::path& root) {
    for (const auto* mode : {"logs"}) {
        fs::create_directories(root / mode);
        fs::copy_file(testPlugin, root / mode / "plugin.exe", fs::copy_options::overwrite_existing);
        write(root / mode / "mode.txt", mode);
        write(root / mode / "plugin.json", manifest(std::string("test.manager.") + mode));
    }
    std::mutex mutex;
    std::vector<std::pair<std::wstring, std::wstring>> lines;
    PluginManager manager(root, [] {}, quick(), [&](const std::wstring& id, const std::wstring& line) {
        std::lock_guard lock(mutex);
        lines.emplace_back(id, line);
    });
    manager.setEnabled({L"test.manager.logs"});
    for (int i = 0; i < 2000; ++i) {
        {
            std::lock_guard lock(mutex);
            if (!lines.empty()) break;
        }
        Sleep(10);
    }
    std::lock_guard lock(mutex);
    require(!lines.empty() && lines[0].first == L"test.manager.logs" && lines[0].second == L"drawn  second line",
        "manager: a log line was lost or kept its control characters");
}

// Panels: what the host sends and accepts, and that the manager draws one only while it is open.
void checkPanels(const fs::path& testPlugin, const fs::path& root) {
    const auto add = [&](const std::string& name, const std::string& mode, bool panel) {
        fs::create_directories(root / name);
        fs::copy_file(testPlugin, root / name / "plugin.exe", fs::copy_options::overwrite_existing);
        write(root / name / "mode.txt", mode);
        auto text = manifest("test.panel." + name);
        if (panel) text.replace(text.find("[\"topbar\"]"), 10, "[\"topbar\",\"panel\"]");
        write(root / name / "plugin.json", text);
    };
    for (const auto* mode : {"panel", "panel-bad", "panel-hang", "panel-crash", "panel-huge"}) add(mode, mode, true);
    add("second", "panel", true);
    add("unlisted", "panel", false);

    { // Without the contribution nothing about panels is sent, and asking does not end the plugin.
        const auto loaded = loadPluginManifest(root / "unlisted");
        PluginProcess plugin(*loaded.manifest, quick());
        require(plugin.start() && plugin.render(L"topbar").has_value(), "panel: unlisted plugin starts");
        require(!plugin.renderPanel(L"main") && !plugin.sendPanelState(L"main", true) && plugin.running() &&
            plugin.error().empty(), "a panel is not asked of a plugin that does not list it");
    }
    {
        const auto loaded = loadPluginManifest(root / "panel");
        require(loaded.manifest && loaded.manifest->offers(L"panel"), "a panel manifest");
        require(describePluginDeclaration(*loaded.manifest).find(L"展開パネル") != std::wstring::npos,
            "the panel is named for approval");
        auto without = *loaded.manifest;
        without.contributes = {L"topbar"};
        const auto profile = root / "approval";
        const std::wstring hash(64, L'a');
        require(approvePlugin(profile, without, hash) && pluginApproved(profile, without, hash) &&
            !pluginApproved(profile, *loaded.manifest, hash), "adding a panel asks for approval again");
        std::string alone = manifest("test.panel.alone");
        alone.replace(alone.find("[\"topbar\"]"), 10, "[\"panel\"]");
        require(!parsePluginManifest(alone, root / "panel").manifest, "a panel needs the top bar");

        PluginProcess plugin(*loaded.manifest, quick());
        require(plugin.start(), "panel: start");
        const auto items = plugin.render(L"topbar");
        require(items && items->size() == 2 && (*items)[0].panel == L"main" && (*items)[1].panel.empty(),
            "a button that opens a panel");
        require(plugin.sendPanelState(L"main", true), "panel.opened");
        const auto view = plugin.renderPanel(L"main");
        require(view && viewPart(*view, L"level") && viewPart(*view, L"off")->disabled && !viewPart(*view, L"none"),
            "a panel view");
    }
    { // A view too large for one message is answered with an error instead of a silent exit.
        const auto loaded = loadPluginManifest(root / "panel-huge");
        PluginProcess plugin(*loaded.manifest, quick());
        require(plugin.start() && !plugin.renderPanel(L"main") && plugin.errorCode() == PluginError::rpc,
            "an oversized view: " + std::to_string(static_cast<int>(plugin.errorCode())));
    }

    std::mutex mutex;
    std::vector<std::wstring> lines;
    PluginManager manager(root, [] {}, quick(), [&](const std::wstring&, const std::wstring& line) {
        std::lock_guard lock(mutex);
        lines.push_back(line);
    });
    const auto logged = [&](std::wstring_view start) {
        std::lock_guard lock(mutex);
        return std::count_if(lines.begin(), lines.end(), [&](const std::wstring& line) { return line.starts_with(start); });
    };
    const auto find = [&](std::wstring_view id) -> PluginStatus {
        for (const auto& status : manager.status())
            if (status.id == id) return status;
        return {};
    };
    const auto settled = [](auto done) { // A first start can be slow under a virus scanner.
        for (int i = 0; i < 2000; ++i) {
            if (done()) return true;
            Sleep(10);
        }
        return false;
    };
    const auto shown = [&](std::wstring_view id) {
        const auto status = find(id);
        return status.panel && status.panel->view ? status.panel->view : nullptr;
    };
    const auto reflects = [&](std::wstring_view id, uint64_t input) {
        const auto status = find(id);
        return status.panel && status.panel->view && status.panel->inputs >= input;
    };
    const std::wstring id = L"test.panel.panel", second = L"test.panel.second";
    manager.setEnabled({id, second});
    require(settled([&] { return find(id).state == PluginState::running && find(second).state == PluginState::running; }),
        "panel: the plugins run");
    require(!find(id).panel && !logged(L"panel-render"), "nothing is drawn before a panel is opened");

    manager.openPanel(id, L"main");
    require(settled([&] { return shown(id) != nullptr; }), "the opened panel is drawn");
    require(settled([&] { return logged(L"opened main") == 1; }), "the plugin is told that it opened");
    const auto toggled = manager.panelInput(id, {L"sync", {}, true});
    require(toggled && settled([&] { return reflects(id, toggled); }), "a toggle reaches the plugin");
    require(viewPart(*shown(id), L"sync")->on, "and the view it draws next");
    require(!manager.panelInput(id, {L"none"}) && !manager.panelInput(id, {L"off"}) &&
        !manager.panelInput(id, {L"sync", 1.0}) && !manager.panelInput(id, {L"level", 101.0}) &&
        !manager.panelInput(id, {L"rows", {}, {}, L"z"}) && !manager.panelInput(second, {L"go"}),
        "inputs the shown view does not take");

    const auto before = logged(L"input level");
    uint64_t last = 0;
    for (int value = 1; value <= 40; ++value) last = manager.panelInput(id, {L"level", static_cast<double>(value)});
    require(last && settled([&] { return reflects(id, last); }), "the newest slider value reaches a view");
    require(viewPart(*shown(id), L"level")->value == 40, "and it is the last one");
    require(settled([&] { return logged(L"input level 40") == 1; }) && logged(L"input level") - before <= 6,
        "slider values are combined: " + std::to_string(logged(L"input level") - before));

    manager.closePanel();
    require(settled([&] { return !find(id).panel && logged(L"closed main") == 1; }), "the panel closes");
    Sleep(200);
    const auto renders = logged(L"panel-render");
    manager.press(id, L"poke"); // The plugin asks to be drawn again; only the top bar is.
    Sleep(400);
    require(logged(L"panel-render") == renders, "a closed panel is not drawn");

    DWORD handlesBefore = 0, handlesAfter = 0;
    for (int round = 0; round < 25; ++round) {
        if (round == 5) GetProcessHandleCount(GetCurrentProcess(), &handlesBefore);
        manager.openPanel(id, L"main");
        require(settled([&] { return shown(id) != nullptr; }), "opened again");
        manager.closePanel();
        require(settled([&] { return !find(id).panel; }), "closed again");
    }
    GetProcessHandleCount(GetCurrentProcess(), &handlesAfter);
    require(handlesAfter <= handlesBefore + 4, "handles after 20 more rounds: " +
        std::to_string(handlesBefore) + " to " + std::to_string(handlesAfter));

    manager.openPanel(id, L"main");
    require(settled([&] { return shown(id) != nullptr; }), "open before switching");
    manager.openPanel(second, L"main");
    require(settled([&] { return shown(second) && !find(id).panel; }), "one panel is open at a time");
    manager.setEnabled({id});
    require(settled([&] { return find(second).id.empty(); }), "turned off");
    manager.setEnabled({id, second});
    require(settled([&] { return find(second).state == PluginState::running; }) && !find(second).panel,
        "a plugin turned off and on again has no panel open");

    { // The permission gate: a plugin without the contribution gets no panel, whatever is asked for.
        const std::wstring unlisted = L"test.panel.unlisted";
        manager.setEnabled({unlisted});
        require(settled([&] { return find(unlisted).state == PluginState::running; }), "unlisted runs");
        require(find(unlisted).items.size() == 2 && find(unlisted).items[0].panel.empty(),
            "its button opens no panel");
        Sleep(200); // For lines of the plugins just turned off.
        const auto opened = logged(L"opened"), drawn = logged(L"panel-render");
        manager.openPanel(unlisted, L"main");
        manager.press(unlisted, L"poke");
        Sleep(500);
        require(!find(unlisted).panel && logged(L"opened") == opened && logged(L"panel-render") == drawn,
            "nothing about panels reaches it");
        manager.closePanel();
    }

    for (const std::string_view mode : {"panel-bad", "panel-hang", "panel-crash"}) {
        const auto broken = L"test.panel." + std::wstring(mode.begin(), mode.end());
        manager.setEnabled({broken, second});
        require(settled([&] { return find(broken).state == PluginState::running &&
            find(second).state == PluginState::running; }), std::string("runs: ").append(mode));
        manager.openPanel(broken, L"main");
        require(settled([&] { return find(broken).state == PluginState::failed; }), std::string("fails: ").append(mode));
        const auto status = find(broken);
        require(!status.panel && status.items.empty() && !status.error.empty(), std::string("says why: ").append(mode));
        require(find(second).state == PluginState::running, std::string("the others keep running: ").append(mode));
    }
    // Trying again: the request to open stays across the restart.
    const std::wstring broken = L"test.panel.panel-crash";
    write(root / "panel-crash" / "mode.txt", "panel");
    manager.restart(broken);
    require(settled([&] { return shown(broken) != nullptr; }), "a failed panel comes back after a restart");
}

// Fields in a panel and in a widget, and the room a widget is told about.
void checkParts(const fs::path& testPlugin, const fs::path& root) {
    const std::wstring id = L"test.parts.plugin";
    fs::create_directories(root / "plugin");
    fs::copy_file(testPlugin, root / "plugin" / "plugin.exe", fs::copy_options::overwrite_existing);
    write(root / "plugin" / "mode.txt", "parts");
    auto text = manifest("test.parts.plugin", "plugin.exe", R"(,"widgets":[{"id":"board","name":"Board",
        "sizes":[{"name":"Small","width":160,"height":80},{"name":"Tall","height":300}],
        "styles":[{"id":"plain","name":"Plain"},{"id":"bold","name":"Bold"}]}])");
    text.replace(text.find("[\"topbar\"]"), 10, "[\"topbar\",\"panel\",\"widget\"]");
    write(root / "plugin" / "plugin.json", text);

    PluginHostInfo host = luardexPluginHost(), older = host, unstyled = host;
    std::erase(older.features, L"widget-size");

    const auto told = [&](const PluginHostInfo& as, std::optional<WidgetRoom> room, std::wstring_view style = {}) {
        const auto loaded = loadPluginManifest(root / "plugin");
        PluginProcess plugin(*loaded.manifest, quick(), {}, as);
        require(plugin.start(), "parts: start");
        const auto view = plugin.renderWidget(L"board", {}, room, style);
        require(view.has_value(), "parts: a widget with a room");
        return view->children.at(1).text;
    };
    require(told(host, WidgetRoom{212, 92}) == L"212 x 92 plain", "a widget is told its room, and the first of its looks");
    require(told(host, WidgetRoom{212, 92}, L"bold") == L"212 x 92 bold" && told(host, WidgetRoom{212, 92}, L"gone") == L"212 x 92 plain",
        "the look that was picked is told, and the first instead of one that is not declared");
    std::erase(unstyled.features, L"widget-style");
    require(told(unstyled, WidgetRoom{212, 92}, L"bold") == L"212 x 92", "a host that does not offer looks says nothing of them");
    {
        const auto loaded = loadPluginManifest(root / "plugin");
        const auto* board = loaded.manifest->widget(L"board");
        require(board && board->sizes.size() == 2 && board->sizes[0].name == L"Small" && board->sizes[0].width == 160 &&
            board->sizes[1].width == 240 && board->sizes[1].height == 300 && board->styles.size() == 2, "the sizes and looks declared");
    }
    require(told(host, {}) == L"no size plain" && told(older, WidgetRoom{212, 92}) == L"no size plain",
        "nothing is said without a room or by a host that does not offer it");

    std::mutex mutex;
    std::vector<std::wstring> lines;
    PluginManager manager(root, [] {}, quick(), [&](const std::wstring&, const std::wstring& line) {
        std::lock_guard lock(mutex);
        lines.push_back(line);
    }, {}, host);
    const auto logged = [&](std::wstring_view line) {
        std::lock_guard lock(mutex);
        return std::count_if(lines.begin(), lines.end(), [&](const std::wstring& each) { return each.starts_with(line); });
    };
    const auto settled = [](auto done) {
        for (int i = 0; i < 2000; ++i) {
            if (done()) return true;
            Sleep(10);
        }
        return false;
    };
    const auto status = [&]() -> PluginStatus {
        const auto all = manager.status();
        return all.empty() ? PluginStatus{} : all.front();
    };
    const auto shown = [&](size_t part) -> std::wstring {
        const auto now = status();
        return now.widgets.empty() || !now.widgets[0].view ? std::wstring{} : now.widgets[0].view->children.at(part).text;
    };
    const auto panel = [&]() -> std::wstring {
        const auto now = status();
        return !now.panel || !now.panel->view ? std::wstring{} : now.panel->view->children.at(0).text;
    };
    const auto typed = [](std::wstring part, std::wstring value, bool committed) {
        PluginPanelInput input;
        input.id = std::move(part);
        input.text = std::move(value);
        input.committed = committed;
        return input;
    };
    manager.setEnabled({id});
    manager.setWidgets({{id, L"board", {}, WidgetRoom{212, 92}}});
    require(settled([&] { return shown(1) == L"212 x 92 plain"; }), "the room reaches a shown widget");
    // A new room is drawn, and no sooner than once a second however often it changes.
    const auto resized = GetTickCount64();
    for (int width = 213; width <= 220; ++width) {
        manager.setWidgets({{id, L"board", {}, WidgetRoom{width, 92}}});
        Sleep(20);
    }
    require(settled([&] { return shown(1) == L"220 x 92 plain"; }), "the last of several rooms is drawn");
    manager.setWidgets({{id, L"board", {}, WidgetRoom{300, 92}}});
    require(settled([&] { return shown(1) == L"300 x 92 plain"; }) && GetTickCount64() - resized >= 900,
        "a new room does not draw a widget more than once a second");
    manager.setWidgets({{id, L"board", {}, WidgetRoom{300, 92}, L"bold"}});
    require(settled([&] { return shown(1) == L"300 x 92 bold"; }), "another look is drawn");

    require(manager.widgetInput(id, L"board", typed(L"entry", L"牛乳", true)) &&
        settled([&] { return shown(0) == L"entry done [牛乳]"; }), "an entry of a widget reaches the plugin");
    require(manager.widgetInput(id, L"board", typed(L"entry", {}, true)) &&
        settled([&] { return shown(0) == L"entry done []"; }), "an empty entry is one, too");
    require(manager.widgetInput(id, L"board", typed(L"entry", L"牛", false)) &&
        settled([&] { return shown(0) == L"entry typed [牛]"; }), "typing in a live field");
    PluginPanelInput mixed = typed(L"entry", L"a", true), bare, finished;
    mixed.number = 1.0;
    bare.id = finished.id = L"entry";
    finished.committed = true;
    for (const auto& refused : {typed(L"note", L"a", false), typed(L"shut", L"a", true), typed(L"none", L"a", true),
             typed(L"entry", std::wstring(129, L'a'), true), typed(L"entry", L"a\nb", true), mixed, bare, finished})
        require(!manager.widgetInput(id, L"board", refused), "input a field does not take");
    require(manager.widgetInput(id, L"board", typed(L"note", std::wstring(128, L'a'), true)) &&
        settled([&] { return shown(0).starts_with(L"note done [aaa"); }), "128 units");

    // Of what is typed only the newest text still waiting is sent; what was entered always is.
    manager.openPanel(id, L"main");
    require(settled([&] { return !panel().empty(); }), "the panel is drawn");
    uint64_t last = 0;
    for (int i = 1; i <= 60; ++i) last = manager.panelInput(id, typed(L"entry", L"p" + std::to_wstring(i), i % 30 == 0));
    require(last && settled([&] { return panel() == L"entry done [p60]"; }), "more texts than may wait");
    require(settled([&] { return logged(L"entry done [p30]") == 1 && logged(L"entry done [p60]") == 1; }),
        "each entry arrives once");
    manager.closePanel();

    // Text that still waits as a panel is left reaches the plugin ahead of the news that the panel is gone, also
    // when another panel takes its place. Several rounds: the manager may or may not have picked the text up by then.
    const auto place = [&](std::wstring_view start) {
        std::lock_guard lock(mutex);
        for (size_t i = 0; i < lines.size(); ++i)
            if (lines[i].starts_with(start)) return i;
        return lines.size();
    };
    for (int round = 0; round < 10; ++round) {
        const auto word = L"last" + std::to_wstring(round), aside = L"side" + std::to_wstring(round);
        const auto closed = L"closed " + aside;
        manager.openPanel(id, aside);
        require(settled([&] { const auto now = status(); return now.panel && now.panel->id == aside && now.panel->view; }),
            "a panel to leave");
        require(manager.panelInput(id, typed(L"entry", word, false)), "typed in it");
        if (round % 2) manager.openPanel(id, L"next");
        else manager.closePanel();
        require(settled([&] { return logged(closed) == 1; }), "the panel is left");
        require(place(L"entry typed [" + word) < place(closed), "the text arrives before the panel closes");
        manager.closePanel();
        require(settled([&] { return !status().panel; }), "closed for the next round");
    }

    // The plugin stops, restarts or is turned off while such a text is on its way: the manager goes on.
    const auto leave = [&] {
        manager.openPanel(id, L"main");
        require(settled([&] { const auto now = status(); return now.panel && now.panel->id == L"main" && now.panel->view; }),
            "a panel to leave");
        require(manager.panelInput(id, typed(L"entry", L"bye", false)), "typed in it");
        manager.closePanel();
    };
    const auto runsAgain = [&](uint64_t before) {
        return settled([&] { return status().state == PluginState::running && status().generation != before; });
    };
    leave();
    auto before = status().generation;
    manager.stop(id);
    require(settled([&] { return status().state == PluginState::failed; }), "stopped as a panel was left");
    before = status().generation;
    manager.restart(id);
    require(runsAgain(before), "and started again");
    leave();
    before = status().generation;
    manager.restart(id);
    require(runsAgain(before), "restarted as a panel was left");
    leave();
    manager.setEnabled({});
    require(settled([&] { return manager.status().empty(); }), "turned off as a panel was left");
    manager.setEnabled({id});
    require(runsAgain(0), "and turned on again");
    leave(); // The manager ends with the text still on its way.
}

void checkWidgets(const fs::path& testPlugin, const fs::path& root) {
    const std::string declared = R"(,"widgets":[
      {"id":"counter","name":"Counter","settings":{"schemaVersion":1,"fields":[
        {"key":"label","label":"Label","type":"string","default":"initial","maxLength":16}]}},
      {"id":"clock","name":"Clock","width":200,"height":64}])";
    const auto add = [&](const std::string& name, const std::string& mode, const std::string& contributes) {
        fs::create_directories(root / name);
        fs::copy_file(testPlugin, root / name / "plugin.exe", fs::copy_options::overwrite_existing);
        write(root / name / "mode.txt", mode);
        auto text = manifest("test.widgets." + name, "plugin.exe", declared);
        text.replace(text.find("[\"topbar\"]"), 10, contributes);
        write(root / name / "plugin.json", text);
    };
    add("both", "widgets", "[\"topbar\",\"widget\"]");
    add("only", "widgets", "[\"widget\"]");
    for (const auto* mode : {"widgets-busy", "widgets-art", "widgets-crash", "widgets-hang"})
        add(mode, mode, "[\"widget\"]");

    { // Declarations.
        const auto loaded = loadPluginManifest(root / "both");
        require(loaded.manifest && loaded.manifest->widgets.size() == 2, "a widget manifest");
        const auto* counter = loaded.manifest->widget(L"counter");
        const auto* clock = loaded.manifest->widget(L"clock");
        require(counter && counter->width == 240 && counter->height == 120 && counter->settings &&
            clock && clock->width == 200 && clock->height == 64 && !clock->settings &&
            !loaded.manifest->widget(L"none"), "declared widgets");
        const auto refused = [&](const std::string& widgets, const std::string& contributes = "[\"topbar\",\"widget\"]") {
            auto text = manifest("test.widgets.bad", "plugin.exe", ",\"widgets\":" + widgets);
            text.replace(text.find("[\"topbar\"]"), 10, contributes);
            return !parsePluginManifest(text, root / "both").manifest;
        };
        require(!refused(R"([{"id":"a","name":"A"}])"), "one widget");
        require(refused(R"([{"id":"a","name":"A"}])", "[\"topbar\"]") && refused("[]") && refused("{}") &&
            refused(R"([{"id":"a","name":"A"},{"id":"a","name":"B"}])") && refused(R"([{"id":"A B","name":"A"}])") &&
            refused(R"([{"id":"a"}])") && refused(R"([{"id":"a","name":"A","width":119}])") &&
            refused(R"([{"id":"a","name":"A","height":481}])") && refused(R"([{"id":"a","name":"A","width":150.5}])") &&
            refused(R"([{"id":"a","name":"A","settings":{"schemaVersion":1,"fields":[]}}])") &&
            refused(R"([{"id":"a","name":"A"},{"id":"b","name":"A"},{"id":"c","name":"A"},{"id":"d","name":"A"},{"id":"e","name":"A"}])"),
            "widget declarations that are refused");
    }
    { // What the user agreed to includes the widgets.
        const auto loaded = loadPluginManifest(root / "both");
        require(describePluginDeclaration(*loaded.manifest).find(L"デスクトップウィジェット") != std::wstring::npos,
            "widgets are named for approval");
        auto without = *loaded.manifest;
        without.widgets.clear();
        auto more = *loaded.manifest;
        more.widgets.push_back({L"extra", L"Extra", 240, 120});
        const auto profile = root / "approval";
        const std::wstring hash(64, L'a');
        require(approvePlugin(profile, without, hash) && pluginApproved(profile, without, hash) &&
            !pluginApproved(profile, *loaded.manifest, hash), "declaring widgets asks for approval again");
        require(approvePlugin(profile, *loaded.manifest, hash) && pluginApproved(profile, *loaded.manifest, hash) &&
            !pluginApproved(profile, more, hash), "so does another widget");
    }
    const PluginHostInfo host = luardexPluginHost();
    PluginHostInfo older = host; // From before the app could show widgets.
    std::erase(older.features, L"widget");
    { // The process calls.
        const auto loaded = loadPluginManifest(root / "only");
        PluginProcess plugin(*loaded.manifest, quick(), {}, host);
        require(plugin.start(), "widgets: start");
        require(!plugin.renderWidget(L"none") && !plugin.sendWidgetState(L"none", true) &&
            !plugin.sendWidgetInput(L"none", {L"add"}) && plugin.running() && plugin.error().empty(),
            "nothing is asked about a widget that is not declared");
        require(plugin.sendWidgetState(L"counter", true), "widget.shown");
        const auto initial = plugin.renderWidget(L"counter");
        require(initial && initial->children.front().text == L"initial", "a widget with default settings");
        const auto given = plugin.renderWidget(L"counter", {PluginValue{std::wstring(L"mine")}});
        require(given && given->children.front().text == L"mine", "a widget with its own settings");
        const auto unfit = plugin.renderWidget(L"counter", {PluginValue{true}});
        require(unfit && unfit->children.front().text == L"initial", "an unfit value is the default");
    }

    std::mutex mutex;
    std::vector<std::wstring> lines;
    const auto logged = [&](std::wstring_view start) {
        std::lock_guard lock(mutex);
        return std::count_if(lines.begin(), lines.end(), [&](const std::wstring& line) { return line.starts_with(start); });
    };
    const auto settled = [](auto done) {
        for (int i = 0; i < 2000; ++i) {
            if (done()) return true;
            Sleep(10);
        }
        return false;
    };
    const std::wstring both = L"test.widgets.both", only = L"test.widgets.only";
    { // A host without widgets keeps running what else the plugin offers, and refuses the rest.
        PluginManager manager(root, [] {}, quick(), [&](const std::wstring&, const std::wstring& line) {
            std::lock_guard lock(mutex);
            lines.push_back(line);
        }, {}, older);
        const auto find = [&](std::wstring_view id) -> PluginStatus {
            for (const auto& status : manager.status())
                if (status.id == id) return status;
            return {};
        };
        manager.setEnabled({both, only});
        require(settled([&] { return find(both).state == PluginState::running &&
            find(only).state == PluginState::failed; }) && find(only).code == PluginError::unsupported,
            "widgets only, on a host without them");
        manager.setWidgets({{both, L"counter"}});
        Sleep(500);
        require(find(both).widgets.empty() && !logged(L"shown") && !logged(L"widget-render"),
            "a host without widgets asks nothing about them");
    }

    auto limits = quick();
    limits.widgetSavingMs = 3000; // Shorter than the app's, and only used while saving is on.
    PluginManager manager(root, [] {}, limits, [&](const std::wstring&, const std::wstring& line) {
        std::lock_guard lock(mutex);
        lines.push_back(line);
    }, {}, host);
    const auto find = [&](std::wstring_view id) -> PluginStatus {
        for (const auto& status : manager.status())
            if (status.id == id) return status;
        return {};
    };
    const auto shown = [&](std::wstring_view id, std::wstring_view widget) -> std::shared_ptr<const ViewNode> {
        for (const auto& state : find(id).widgets)
            if (state.id == widget) return state.view;
        return nullptr;
    };
    const auto reflected = [&](std::wstring_view id, std::wstring_view widget) -> uint64_t {
        for (const auto& state : find(id).widgets)
            if (state.id == widget) return state.inputs;
        return 0;
    };
    const auto first = [&](std::wstring_view id, std::wstring_view widget) {
        const auto view = shown(id, widget);
        return view ? view->children.at(0).text : std::wstring{};
    };
    manager.setEnabled({only});
    const bool ready = settled([&] { return find(only).state == PluginState::idle; });
    if (!ready) { // It has failed now and then, and the reason is not known.
        const auto status = find(only);
        std::fprintf(stderr, "  %s: state %d, code %d, phase [%s], error [%s]\n", winrt::to_string(only).c_str(),
            static_cast<int>(status.state), static_cast<int>(status.code), winrt::to_string(status.phase).c_str(),
            winrt::to_string(status.error).c_str());
    }
    require(ready, "a widget-only plugin waits for a widget");
    Sleep(300);
    require(find(only).state == PluginState::idle && !find(only).pid && find(only).widgets.empty() &&
        !logged(L"widget-render") && !logged(L"shown"), "nothing runs or is drawn before a widget is on screen");
    require(!manager.widgetInput(only, L"counter", {L"add"}), "no input to a widget that is not shown");

    manager.setWidgets({{only, L"counter", {PluginValue{std::wstring(L"mine")}}}, {only, L"clock"},
        {only, L"none"}, {only, L"counter"}});
    require(settled([&] { return shown(only, L"counter") && shown(only, L"clock"); }), "both widgets are drawn");
    require(find(only).widgets.size() == 2 && first(only, L"counter") == L"mine", "only declared ones, once each");
    require(settled([&] { return logged(L"shown counter") == 1 && logged(L"shown clock") == 1; }), "they are told");

    // Held to the redraw interval, five presses one after another would take four seconds or more.
    const auto pressed = GetTickCount64();
    for (int press = 1; press <= 5; ++press) {
        const auto number = manager.widgetInput(only, L"counter", {L"add"});
        require(number && settled([&] { return reflected(only, L"counter") >= number &&
            shown(only, L"counter")->children.at(1).text == std::to_wstring(press); }),
            "a press reaches the plugin and shows");
    }
    require(GetTickCount64() - pressed < 3500, "what the user did is not held to the redraw interval");
    require(!manager.widgetInput(only, L"counter", {L"none"}) && !manager.widgetInput(only, L"clock", {L"add"}) &&
        !manager.widgetInput(only, L"counter", {L"level", 101.0}) && !manager.widgetInput(both, L"counter", {L"add"}),
        "inputs the shown widget does not take");

    manager.setWidgets({{only, L"counter", {PluginValue{std::wstring(L"other")}}}, {only, L"clock"}});
    require(settled([&] { return first(only, L"counter") == L"other"; }), "changed settings are drawn");
    require(logged(L"shown counter") == 1, "without being shown anew");

    const std::weak_ptr<const ViewNode> beforeReturn = shown(only, L"counter");
    manager.setWidgets({{only, L"clock"}});
    require(settled([&] { return find(only).widgets.size() == 1 && logged(L"hidden counter") == 1; }), "one leaves");
    manager.setWidgets({});
    require(settled([&] { return find(only).widgets.empty() && logged(L"hidden clock") == 1; }), "all leave");
    Sleep(200);
    const auto quiet = logged(L"widget-render");
    Sleep(1300);
    require(logged(L"widget-render") == quiet && find(only).state == PluginState::running,
        "nothing is drawn while none is on screen");

    // Whoever waits for the view of an input has to forget that number with the widget, or would refuse this view.
    manager.setWidgets({{only, L"counter"}});
    require(settled([&] { return shown(only, L"counter") != nullptr; }) && reflected(only, L"counter") == 0 &&
        shown(only, L"counter")->children.at(1).text == L"5", "a widget shown again counts its inputs from the start");
    require(settled([&] { return beforeReturn.expired(); }), "the new drawing replaces the saved view");
    const auto again = manager.widgetInput(only, L"counter", {L"add"});
    require(again && settled([&] { return reflected(only, L"counter") == again &&
        shown(only, L"counter")->children.at(1).text == L"6"; }), "and reflects the next one by its number");
    // One that is not sent before the widget leaves is not kept for its return.
    require(manager.widgetInput(only, L"counter", {L"add"}) != 0, "a last press");
    manager.setWidgets({});
    require(settled([&] { return find(only).widgets.empty(); }), "it leaves");
    manager.setWidgets({{only, L"counter"}});
    require(settled([&] { return shown(only, L"counter") != nullptr; }) && reflected(only, L"counter") == 0,
        "the last press before it left does not count either");
    // The pointer can reach a widget that was taken for hidden. It is asked for again and what was pressed is sent
    // at once, before the plugin has drawn it anew.
    const auto last = shown(only, L"counter")->children.at(1).text;
    manager.setWidgets({});
    require(settled([&] { return find(only).widgets.empty(); }), "it is taken for hidden");
    manager.setWidgets({{only, L"counter"}});
    const auto early = manager.widgetInput(only, L"counter", {L"add"});
    require(early && settled([&] { return reflected(only, L"counter") == early &&
        shown(only, L"counter")->children.at(1).text == std::to_wstring(std::stoi(last) + 1); }),
        "a press right after a return is not lost");
    manager.setWidgets({});
    // Gone from what is published first, or the view of before could be taken for one drawn anew below.
    require(settled([&] { return find(only).widgets.empty(); }), "gone before it is shown again");
    { // The view kept for a widget that left goes with its plugin. Nothing but the manager holds these.
        const auto back = [&] {
            manager.setEnabled({only});
            manager.setWidgets({{only, L"counter"}});
            require(settled([&] { return find(only).state == PluginState::running; }), "it runs again");
            require(settled([&] { return shown(only, L"counter") != nullptr; }), "its widget is drawn");
        };
        back();
        const std::weak_ptr<const ViewNode> left = shown(only, L"counter");
        manager.setWidgets({});
        require(settled([&] {
            const auto status = find(only);
            return status.state == PluginState::running && status.widgets.empty();
        }), "the widget left while the plugin kept running");
        require(!left.expired(), "kept for its return");
        manager.setEnabled({});
        require(settled([&] { return manager.status().empty() && left.expired(); }),
            "the view goes when the plugin is turned off");
        back();
        // As the app does it: turned off first, then its widgets are taken off, perhaps before the worker looked.
        const std::weak_ptr<const ViewNode> last = shown(only, L"counter");
        manager.setEnabled({});
        manager.setWidgets({});
        require(settled([&] { return last.expired(); }), "also when the widgets are taken off right after");
        manager.setEnabled({only});
        manager.setWidgets({{only, L"counter"}});
        require(settled([&] { return find(only).state == PluginState::running; }), "on again");
        require(settled([&] { return shown(only, L"counter") != nullptr; }), "drawn before a stop");
        const std::weak_ptr<const ViewNode> stopped = shown(only, L"counter");
        manager.setWidgets({});
        require(settled([&] { return find(only).widgets.empty(); }) && !stopped.expired(), "hidden before a stop");
        manager.stop(only); // Still enabled, but its process will not return.
        require(settled([&] { return find(only).phase == pluginStoppedPhase && stopped.expired(); }),
            "stopping a plugin releases its hidden widget");
        manager.restart(only);
        require(settled([&] { return find(only).state == PluginState::idle; }), "ready after a stop");
    }

    // However often it asks, a widget is drawn at most about once a second.
    const std::wstring busy = L"test.widgets.widgets-busy";
    manager.setEnabled({busy, only});
    manager.setWidgets({{busy, L"clock"}});
    require(settled([&] { return find(busy).state == PluginState::running; }), "busy runs");
    require(settled([&] { return shown(busy, L"clock") != nullptr; }), "busy is drawn");
    const auto start = logged(L"widget-render clock");
    const auto since = GetTickCount64();
    Sleep(2500);
    const auto drawn = logged(L"widget-render clock") - start;
    const auto most = static_cast<long long>((GetTickCount64() - since) / 1000) + 2;
    require(drawn >= 1 && drawn <= most, "redraws are held to the interval: " + std::to_string(drawn));

    { // A widget that a window hides is not asked for, while the others go on. busy asks again at once.
        struct Placed {
            PluginWidgetRequest request;
            bool hidden{};
            uint64_t sent{}, reflected{};
        };
        std::vector<std::unique_ptr<Placed>> desk;
        for (const auto* widget : {L"counter", L"clock"})
            desk.push_back(std::make_unique<Placed>(Placed{{busy, widget}}));
        const auto ask = [&] { manager.setWidgets(askedWidgets<PluginWidgetRequest>(desk)); };
        ask();
        require(settled([&] { return shown(busy, L"counter") && shown(busy, L"clock"); }), "both are asked for");
        Placed& counter = *desk.front();
        counter.sent = manager.widgetInput(busy, L"counter", {L"add"});
        require(counter.sent && settled([&] { return reflected(busy, L"counter") >= counter.sent; }),
            "a press before it is hidden");
        counter.reflected = reflected(busy, L"counter");
        const auto before = find(busy);
        const auto told = logged(L"hidden counter");

        counter.hidden = true;
        ask();
        require(settled([&] { return !shown(busy, L"counter") && logged(L"hidden counter") == told + 1; }),
            "a hidden widget leaves");
        const auto held = logged(L"widget-render counter"), other = logged(L"widget-render clock");
        Sleep(2500);
        require(logged(L"widget-render counter") == held && logged(L"widget-render clock") > other,
            "only the hidden one stops being drawn");
        require(find(busy).state == PluginState::running && find(busy).pid == before.pid && find(busy).error.empty(),
            "a hidden widget is no failure of its plugin");

        counter.hidden = false;
        ask();
        require(settled([&] { return shown(busy, L"counter") != nullptr; }), "it is drawn again when seen again");
        require(widgetViewDue(reflected(busy, L"counter"), counter.sent, true, counter.reflected),
            "the view after its return is taken over, though it was used before it was hidden");
    }
    { // A window is named when it becomes why a widget is left out, also after the desktop could not be shown.
        struct Marked { bool hidden{}; HWND coveredBy{}; } widget;
        const HWND one = reinterpret_cast<HWND>(1), other = reinterpret_cast<HWND>(2);
        const auto mark = [&](bool hidden, HWND behind) { return markWidget(widget, hidden, behind); };
        auto found = mark(true, nullptr);
        require(found.changed && !found.named, "a desktop that cannot be shown names no window");
        found = mark(true, one);
        require(!found.changed && found.named, "the window found on the way back is named, though nothing else changed");
        found = mark(true, one);
        require(!found.changed && !found.named, "and only then");
        found = mark(true, other);
        require(!found.changed && found.named, "the window that turns out to cover it, once the list is read again");
        found = mark(false, nullptr);
        require(found.changed && !found.named, "seen again");
        found = mark(true, other);
        require(found.changed && found.named, "hidden anew");
        widget.hidden = false; // As when the pointer reaches it.
        found = mark(true, other);
        require(found.named, "hidden after the pointer reached it");
    }
    static_assert(widgetHidden(true, false, false, false, true) && !widgetHidden(true, false, false, false, false) &&
        !widgetHidden(true, false, true, false, true) && !widgetHidden(true, false, false, true, true) &&
        widgetHidden(true, true, false, false, false) && widgetHidden(true, true, false, true, false),
        "arranging and typing keep a widget drawn, a covered desktop does not");
    static_assert(!widgetHidden(false, false, false, false, true) && widgetHidden(false, true, false, false, false),
        "with the setting off a window hides nothing, a covered desktop still does");
    { // Either of the two savings of Windows is enough, and other power settings say nothing.
        PowerSaving power;
        require(!power.on(), "nothing saves at first");
        const bool noted = power.note(GUID_SESSION_DISPLAY_STATUS, 1);
        require(!noted && !power.on(), "another power setting says nothing");
        require(power.note(GUID_POWER_SAVING_STATUS, 1) && power.on(), "the battery saver");
        require(power.note(GUID_ENERGY_SAVER_STATUS, ENERGY_SAVER_OFF) && power.on(),
            "the battery saver where the energy saver says it is off");
        require(power.note(GUID_POWER_SAVING_STATUS, 0) && !power.on(), "neither");
        require(power.note(GUID_ENERGY_SAVER_STATUS, ENERGY_SAVER_STANDARD) && power.on(), "the energy saver");
        require(power.note(GUID_ENERGY_SAVER_STATUS, ENERGY_SAVER_HIGH_SAVINGS) && power.on(), "its stronger form");
        require(power.note(GUID_POWER_SAVING_STATUS, 0) && power.on() &&
            power.note(GUID_ENERGY_SAVER_STATUS, ENERGY_SAVER_OFF) && !power.on(), "each is kept by itself");
    }
    { // While Windows saves battery: less often, but not right after a use and not on the way back.
        static_assert(widgetRedrawMs(false, 10000, 9999, 1000, 5000) == 1000 &&
            widgetRedrawMs(true, 10000, 0, 1000, 5000) == 5000 &&
            widgetRedrawMs(true, 10000, 5001, 1000, 5000) == 1000 &&
            widgetRedrawMs(true, 10000, 5000, 1000, 5000) == 5000);
        manager.setWidgets({{busy, L"clock"}});
        require(settled([&] { return find(busy).widgets.size() == 1; }), "the clock alone");
        manager.setWidgetSaving(true);
        Sleep(200);
        const auto from = logged(L"widget-render clock");
        const auto began = GetTickCount64();
        Sleep(6200);
        const auto paced = logged(L"widget-render clock") - from;
        const auto allowed = static_cast<long long>((GetTickCount64() - began) / 3000) + 1;
        require(paced >= 1 && paced <= allowed, "redraws while saving battery: " + std::to_string(paced));

        const auto back = GetTickCount64();
        const auto counted = logged(L"widget-render counter");
        manager.setWidgets({{busy, L"counter"}});
        require(settled([&] { return shown(busy, L"counter") != nullptr; }) && GetTickCount64() - back < 2500,
            "one that comes back is drawn without waiting");
        // A plugin draws what it has at once and the new figure a moment later: that is not held back either.
        const bool twice = settled([&] { return logged(L"widget-render counter") - counted >= 2; });
        const auto second = GetTickCount64() - back;
        std::printf("while saving battery, the second drawing after a return: %llu ms\n",
            static_cast<unsigned long long>(second));
        require(twice && second < 2500, "the second drawing after a return took " + std::to_string(second) + " ms");
        Sleep(static_cast<DWORD>(3300 - second)); // Past the time in which a return counts as a use.
        const auto unused = logged(L"widget-render counter");
        const auto press = manager.widgetInput(busy, L"counter", {L"add"});
        Sleep(2600);
        require(press && reflected(busy, L"counter") >= press && logged(L"widget-render counter") - unused >= 2,
            "what follows a use is not held back: " + std::to_string(logged(L"widget-render counter") - unused));
        Sleep(600);
        manager.setWidgetSaving(false);
        const auto normal = logged(L"widget-render counter");
        Sleep(2600);
        require(logged(L"widget-render counter") - normal >= 2, "the usual interval comes back");
    }

    // In turn, ahead, and giving back: at once when never drawn or cleared by a use; else the turn, but no later than
    // one and a half spacings after the last drawing, and never under the longer spacing while saving battery.
    static_assert(widgetDue(false, 10000, 0, 0, 0, 0, 1000, 5000) == 0 &&
        widgetDue(false, 10000, 0, 9900, 0, 0, 1000, 5000) == 0 &&
        widgetDue(false, 10000, 9900, 9900, 0, 0, 1000, 5000) == 10900 &&
        widgetDue(false, 10000, 10100, 9900, 0, 0, 1000, 5000) == 11100 &&
        widgetDue(false, 10000, 9900, 9900, 0, 11000, 1000, 5000) == 0 &&
        widgetDue(false, 10000, 10900, 9900, 0, 11000, 1000, 5000) == 0 &&
        widgetDue(false, 10000, 11000, 9900, 0, 11000, 1000, 5000) == 11400 &&
        widgetDue(false, 11000, 10900, 9900, 0, 11000, 1000, 5000) == 11400,
        "two turns ahead at most, for a while, and given back a half spacing at a time");
    static_assert(widgetDue(true, 10000, 9900, 9900, 0, 11000, 1000, 5000) == 14900 &&
        widgetDue(true, 10000, 11900, 9900, 0, 11000, 1000, 5000) == 15400,
        "while saving battery, nothing ahead and no drawing sooner than the longer spacing");
    static_assert(widgetTurn(10000, 0, 1000) == 10000 && widgetTurn(10000, 8000, 1000) == 10000 &&
        widgetTurn(10000, 9900, 1000) == 10900 && widgetTurn(10000, 10900, 1000) == 11900 &&
        widgetTurn(1000000, 10900, 1000) == 1000000, "turns do not pile up across a jump of the clock");
    { // By a made-up clock, with the two rules the host draws by.
        struct Made {
            std::vector<ULONGLONG> times; // Of the drawings.
            ULONGLONG gap = 0, late = 0;  // The longest between two drawings, and after a change of the track.
            size_t most() const { // The most drawings in any 60 seconds.
                size_t found = 0;
                for (size_t first = 0, end = 0; first < times.size(); ++first) {
                    while (end < times.size() && times[end] < times[first] + 60000) ++end;
                    found = std::max(found, end - first);
                }
                return found;
            }
        };
        // A widget that asks all the time, or one that asks a second after it was drawn, as for its position, with a
        // change of the track that often.
        const auto made = [](bool saving, bool ticking, ULONGLONG span, ULONGLONG every) {
            Made result;
            ULONGLONG rendered = 0, drawn = 0, soon = 0, changed = 0;
            bool stale = false;
            for (ULONGLONG now = 1; now <= span; now += 10) {
                if (!ticking || now >= drawn + 1000) stale = true;
                if (every && now % every == 501) {
                    stale = true;
                    soon = now + 1000;
                    changed = now;
                }
                if (!stale || now < widgetDue(saving, now, rendered, drawn, 0, soon, 1000, 5000)) continue;
                if (drawn) result.gap = std::max(result.gap, now - drawn);
                if (changed) result.late = std::max(result.late, now - changed);
                changed = 0;
                rendered = widgetTurn(now, rendered, 1000);
                drawn = now;
                stale = false;
                result.times.push_back(now);
            }
            return result;
        };
        require(made(false, false, 3600000, 0).most() == 60 && made(false, true, 3600000, 0).most() == 60,
            "once a second without a change of the track");
        for (const bool ticking : {false, true})
            for (const ULONGLONG every : {100ULL, 1500ULL, 3000ULL, 4000ULL, 7000ULL, 180000ULL}) {
                const auto run = made(false, ticking, 3600000, every);
                const auto what = std::string(ticking ? "for a position" : "all the time") + ", a change every " +
                    std::to_string(every) + " ms: " + std::to_string(run.most()) + " in 60 s, stood still " +
                    std::to_string(run.gap) + " ms, a change waited " + std::to_string(run.late) + " ms";
                require(run.most() <= 62, "at most two drawings more in any 60 seconds: " + what);
                require(run.gap <= 1500, "what is shown never stands still for long: " + what);
                require(run.late <= (every >= 4000 ? 0ULL : 1500ULL), "a change is drawn as it comes: " + what);
            }
        require(made(true, false, 60000, 0).times.size() == 12 && made(true, false, 60000, 1500).times.size() == 12,
            "while saving battery, a change of the track takes nothing ahead");
    }
    { // The host draws the art of a new track at once: what the plugin writes beside it is not held back.
        const std::wstring art = L"test.widgets.widgets-art";
        manager.setEnabled({art});
        manager.setWidgets({{art, L"clock"}});
        require(settled([&] { return shown(art, L"clock") != nullptr; }), "a widget with art is drawn");
        // Right after a drawing, when the next one is furthest off, another track is named.
        int track = 0;
        const auto change = [&] {
            const auto seen = logged(L"widget-render clock");
            require(settled([&] { return logged(L"widget-render clock") > seen; }), "it goes on drawing");
            const auto drawn = logged(L"widget-render clock");
            manager.setMedia({true, L"Track " + std::to_wstring(++track), L"Singer"});
            return drawn;
        };
        const auto waited = [&] {
            const auto drawn = change();
            const auto at = GetTickCount64();
            require(settled([&] { return logged(L"widget-render clock") > drawn; }), "drawn after the change");
            return GetTickCount64() - at;
        };
        Sleep(1200);
        const auto from = logged(L"widget-render clock");
        const auto changing = GetTickCount64();
        for (int round = 0; round < 3; ++round) {
            const auto took = waited();
            std::printf("after a change of the track, a widget with art is drawn: %llu ms\n",
                static_cast<unsigned long long>(took));
            require(took < 600, "the title does not wait for the interval: " + std::to_string(took) + " ms");
            // What was taken ahead is given back a little at a time: the drawings do not stop for long.
            auto seen = logged(L"widget-render clock");
            auto drawnAt = GetTickCount64();
            ULONGLONG longest = 0;
            for (const auto until = drawnAt + 4000; GetTickCount64() < until; Sleep(10)) {
                const auto count = logged(L"widget-render clock");
                if (count == seen) continue;
                seen = count;
                longest = std::max(longest, GetTickCount64() - drawnAt);
                drawnAt = GetTickCount64();
            }
            std::printf("and then drawn at least every %llu ms\n", static_cast<unsigned long long>(longest));
            require(longest < 2400, "drawing stops while turns are given back: " + std::to_string(longest) + " ms");
        }
        const auto total = logged(L"widget-render clock") - from;
        const auto limit = static_cast<long long>((GetTickCount64() - changing) / 1000) + 3;
        require(total <= limit, "however many changes, no more often: " + std::to_string(total));

        // Whether nothing is drawn for a while after a change: the next turn has not come.
        const auto held = [&] {
            const auto before = change();
            Sleep(300);
            return logged(L"widget-render clock") == before;
        };
        manager.setWidgetSaving(true);
        Sleep(3300); // Past the time in which coming on screen counts as a use.
        require(held(), "a change of the track hurries nothing while saving battery");
        manager.setWidgetSaving(false);
        manager.setEnabled({busy});
        manager.setWidgets({{busy, L"clock"}});
        require(settled([&] { return find(busy).state == PluginState::running && shown(busy, L"clock"); }),
            "one without art");
        require(held(), "a widget that shows no art is not hurried");
    }

    manager.setEnabled({only});
    manager.setWidgets({{only, L"counter"}});
    require(settled([&] { return shown(only, L"counter") != nullptr; }), "it is drawn again");
    for (const std::string_view mode : {"widgets-crash", "widgets-hang"}) {
        const auto broken = L"test.widgets." + std::wstring(mode.begin(), mode.end());
        manager.setEnabled({broken, only});
        manager.setWidgets({{broken, L"clock"}, {only, L"counter"}});
        require(settled([&] { return shown(broken, L"clock") != nullptr; }), "drawn before a failure");
        const std::weak_ptr<const ViewNode> clock = shown(broken, L"clock");
        manager.setWidgets({{broken, L"counter"}, {only, L"counter"}});
        require(settled([&] { return find(broken).state == PluginState::failed; }), std::string("fails: ").append(mode));
        require(settled([&] { return clock.expired(); }), std::string("releases the previous widget: ").append(mode));
        require(find(broken).widgets.empty() && !find(broken).error.empty(), std::string("says why: ").append(mode));
        require(find(only).state == PluginState::running && shown(only, L"counter") != nullptr,
            std::string("the others keep their widgets: ").append(mode));
    }
    // The request stays across a restart.
    write(root / "widgets-crash" / "mode.txt", "widgets");
    const std::wstring crashed = L"test.widgets.widgets-crash";
    manager.setEnabled({crashed});
    manager.setWidgets({{crashed, L"counter"}});
    manager.restart(crashed);
    require(settled([&] { return shown(crashed, L"counter") != nullptr; }), "a widget comes back after a restart");
}

// The launcher search: who is sent the query, what comes back, and what a choice is checked against.
void checkSearch(const fs::path& testPlugin, const fs::path& root) {
    const std::string declared = R"(,"permissions":["launcher:query"])";
    const auto add = [&](const std::string& name, const std::string& mode, const std::string& contributes) {
        fs::create_directories(root / name);
        fs::copy_file(testPlugin, root / name / "plugin.exe", fs::copy_options::overwrite_existing);
        write(root / name / "mode.txt", mode);
        auto text = manifest("test.search." + name, "plugin.exe", declared);
        text.replace(text.find("[\"topbar\"]"), 10, contributes);
        write(root / name / "plugin.json", text);
    };
    add("both", "search", "[\"topbar\",\"search\"]");
    add("only", "search", "[\"search\"]");
    for (const auto* mode : {"search-slow", "search-bad", "search-error", "search-crash"})
        add(mode, mode, "[\"topbar\",\"search\"]");

    { // The contribution and the permission go together, and are named for approval.
        const auto refused = [&](const std::string& extra, const std::string& contributes) {
            auto text = manifest("test.search.bad", "plugin.exe", extra);
            text.replace(text.find("[\"topbar\"]"), 10, contributes);
            return !parsePluginManifest(text, root / "both").manifest;
        };
        require(refused("", "[\"search\"]") && refused(declared, "[\"topbar\"]") && !refused(declared, "[\"search\"]"),
            "search and launcher:query only together");
        const auto loaded = loadPluginManifest(root / "both");
        require(describePluginDeclaration(*loaded.manifest).find(L"入力した語") != std::wstring::npos,
            "approval says the query is received");
        auto without = *loaded.manifest;
        without.contributes = {L"topbar"};
        without.permissions.clear();
        const auto profile = root / "approval";
        const std::wstring hash(64, L'a');
        require(approvePlugin(profile, without, hash) && !pluginApproved(profile, *loaded.manifest, hash),
            "adding search asks for approval again");
        // An approval given while only the search window was named does not cover the list of apps.
        require(approvePlugin(profile, *loaded.manifest, hash) && pluginApproved(profile, *loaded.manifest, hash), "search: approved");
        const auto record = profile / "plugin-approvals" / "test.search.both.json";
        std::string saved;
        {
            std::ifstream input(record, std::ios::binary);
            saved.assign(std::istreambuf_iterator<char>(input), {});
        }
        const auto at = saved.find("\"version\":3");
        require(at != std::string::npos, "search: the approval records version 3");
        saved.replace(at, 11, "\"version\":1");
        write(record, saved);
        require(!pluginApproved(profile, *loaded.manifest, hash) && approvePlugin(profile, *loaded.manifest, hash) &&
            pluginApproved(profile, *loaded.manifest, hash), "search: an earlier approval is asked again");
    }
    const PluginHostInfo host = luardexPluginHost();
    PluginHostInfo older = host; // From before the launcher asked plugins.
    std::erase(older.features, L"search");
    require(pluginRunnable(*loadPluginManifest(root / "only").manifest, host) &&
        !pluginRunnable(*loadPluginManifest(root / "only").manifest, older), "search only needs the feature");

    const HANDLE arrival = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const auto answer = [&](PluginProcess& plugin, DWORD wait) {
        const auto due = GetTickCount64() + wait;
        std::optional<std::vector<PluginSearchResult>> found;
        while (!(found = plugin.takeSearch()) && plugin.error().empty() && GetTickCount64() < due)
            WaitForSingleObject(arrival, 20);
        return found;
    };
    { // The process calls.
        const auto loaded = loadPluginManifest(root / "both");
        PluginProcess plugin(*loaded.manifest, quick(), {}, host);
        plugin.signalOnArrival(arrival);
        require(plugin.start(), "search: start");
        require(plugin.sendSearch(L"abc", 1) && !plugin.sendSearch(L"abcd", 2), "one question at a time");
        const auto found = answer(plugin, 3000);
        require(found && found->size() == 2 && (*found)[0].id == L"length" && (*found)[0].title == L"3" &&
            (*found)[0].note == L"characters" && (*found)[0].category == L"Test" && (*found)[0].glyph == 0xE721 &&
            (*found)[1].note.empty() && !(*found)[1].glyph, "the results");
        require(!plugin.sendSearch(L"", 3) && !plugin.sendSearch(std::wstring(257, L'a'), 3),
            "nothing empty or too long is asked");
        require(plugin.activateSearch(L"length", 1) && !plugin.activateSearch(L"Not An Id", 1), "a choice");
    }
    { // A theme redraw can read the search response before the manager gets back to its deadline check.
        static_assert(PluginProcess::onTime(499, 500) && !PluginProcess::onTime(500, 500) &&
            !PluginProcess::onTime(501, 500));
        const auto loaded = loadPluginManifest(root / "both");
        auto limits = quick();
        limits.requestMs = 500;
        PluginProcess plugin(*loaded.manifest, limits, {}, host);
        require(plugin.start() && plugin.sendSearch(L"deadline", 1), "overlapping search");
        Sleep(350);
        require(plugin.render(L"topbar") && plugin.error().empty(), "render survives the late answer");
        require(!plugin.takeSearch(), "render cannot rescue an expired search result");
        plugin.withhold({L"launcher:query"});
        require(!plugin.sendSearch(L"abc", 2), "a stopped query is not sent");
        plugin.withhold({});
        require(plugin.sendSearch(L"abc", 2), "next query accepted");
        Sleep(650);
        require(plugin.takeSearch().has_value(), "a timely reply stays valid if consumed later");
        require(plugin.sendSearch(L"deadline", 3), "standalone search");
        Sleep(800);
        require(!plugin.takeSearch() && plugin.running(), "late queued answer is discarded without stopping");
    }
    { // An answer nobody waits for any more does not count against the next request.
        const auto loaded = loadPluginManifest(root / "search-slow");
        PluginProcess plugin(*loaded.manifest, quick(), {}, host);
        plugin.signalOnArrival(arrival);
        require(plugin.start() && plugin.sendSearch(L"slow", 1), "slow search sent");
        plugin.cancelSearch(1);
        plugin.abandonSearch();
        Sleep(1000);
        require(plugin.render(L"topbar") && plugin.error().empty(), "a late answer is ignored");
        require(!plugin.takeSearch(), "and is not taken for another");
    }
    { // A plugin without the permission is never asked.
        const auto loaded = loadPluginManifest(root / "both");
        auto silent = *loaded.manifest;
        silent.permissions.clear();
        PluginProcess plugin(silent, quick(), {}, host);
        require(plugin.start() && !plugin.sendSearch(L"abc", 1), "no query without the permission");
    }

    std::mutex mutex;
    std::vector<std::wstring> lines;
    const auto logged = [&](std::wstring_view start) {
        std::lock_guard lock(mutex);
        return std::count_if(lines.begin(), lines.end(), [&](const std::wstring& line) { return line.starts_with(start); });
    };
    const auto settled = [](auto done) {
        for (int i = 0; i < 1000; ++i) {
            if (done()) return true;
            Sleep(10);
        }
        return false;
    };
    const std::wstring both = L"test.search.both", only = L"test.search.only", slow = L"test.search.search-slow",
        bad = L"test.search.search-bad", failing = L"test.search.search-error", crashing = L"test.search.search-crash";
    CloseHandle(arrival); // The processes above are gone.
    PluginManager manager(root, [] {}, quick(), [&](const std::wstring&, const std::wstring& line) {
        std::lock_guard lock(mutex);
        lines.push_back(line);
    }, {}, host);
    const auto find = [&](std::wstring_view id) -> PluginStatus {
        for (const auto& status : manager.status())
            if (status.id == id) return status;
        return {};
    };
    const auto title = [&](std::wstring_view id, uint64_t generation) -> std::wstring {
        const auto status = find(id);
        if (!status.search || status.search->generation != generation || status.search->results.empty()) return {};
        return status.search->results.front().title;
    };
    manager.setEnabled({both, only, failing});
    require(settled([&] { return find(both).state == PluginState::running &&
        find(only).state == PluginState::idle && find(failing).state == PluginState::running; }),
        "those with a top bar item run, one that only searches waits");
    const auto first = manager.setSearch(L"abc");
    require(settled([&] { return title(both, first) == L"3" && title(only, first) == L"3"; }), "both answer");
    require(settled([&] { return find(failing).search && find(failing).search->results.empty(); }) &&
        find(failing).state == PluginState::running, "an error answer offers nothing");
    require(manager.setSearch(L"abc") == first, "the same query is not asked again");
    require(!manager.activateSearch(both, L"forged", first) && !manager.activateSearch(both, L"length", first + 1) &&
        !manager.activateSearch(L"test.search.none", L"length", first), "a choice that was not offered is refused");
    require(manager.activateSearch(both, L"length", first), "a choice that was offered");
    const auto second = manager.setSearch(L"abcde");
    require(!manager.activateSearch(both, L"length", first), "a choice from an older query is refused");
    require(settled([&] { return logged(L"chosen length") == 1; }), "the plugin is told of the choice");
    require(settled([&] { return title(both, second) == L"5"; }), "the new query is answered");
    const auto closed = manager.setSearch(L"");
    require(settled([&] { return !find(both).search && !find(only).search; }), "closing drops the candidates");
    require(!manager.activateSearch(both, L"length", closed) && !manager.activateSearch(both, L"length", second),
        "nothing can be chosen after closing");
    require(manager.setSearch(L"   ") == closed, "blank is closed");

    { // A stopped query: the plugin is not asked, not even about what was typed before it was allowed again.
        add("told", "search-told", "[\"topbar\",\"search\"]");
        const std::wstring told = L"test.search.told";
        const auto stop = std::vector<std::wstring>{pluginStopKey(told, L"launcher:query")};
        manager.setStops(stop);
        manager.setEnabled({both, only, told});
        require(settled([&] { return find(told).state == PluginState::running; }), "told: it runs");
        const auto asked = manager.setSearch(L"abc");
        require(settled([&] { return title(both, asked) == L"3"; }), "told: the others are still asked");
        manager.setStops({});
        const auto later = manager.setSearch(L"abcd");
        require(settled([&] { return title(told, later) == L"4"; }), "told: asked once allowed");
        // One pipe, in order: a question it had been sent before would be in the log by now.
        require(settled([&] { return logged(L"asked 4") == 1; }) && logged(L"asked 3") == 0,
            "told: nothing typed while it was stopped reached it");
        manager.setStops(stop);
        require(settled([&] { return !find(told).search; }), "told: stopping takes its candidates away");
        const auto more = manager.setSearch(L"abcdef");
        require(settled([&] { return title(both, more) == L"6"; }), "told: the others answer");
        manager.setStops({});
        const auto last = manager.setSearch(L"abcdefg");
        require(settled([&] { return title(told, last) == L"7" && logged(L"asked 7") == 1; }) && logged(L"asked 6") == 0,
            "told: nor after it was stopped again");
        // Allowed again while the query stays as it was typed. A press of its button, once logged, shows that the
        // plugin's turn has passed; a question sent before the press would be in the log too.
        const auto pressed = [&](int times) {
            manager.press(told, L"poke");
            return settled([&] { return logged(L"poked") == times; });
        };
        require(settled([&] { return !find(told).items.empty(); }), "told: its button is there");
        manager.setStops(stop);
        manager.setSearch(L"unchanged"); // 9 characters.
        require(pressed(1), "told: a turn while stopped");
        manager.setStops({});
        require(pressed(2) && pressed(3) && logged(L"asked 9") == 0,
            "told: the query that was there while stopped is not asked about later");
        manager.setSearch(L"");
        // Stopped, and typed into, while the plugin is busy drawing: the turn that was under way asks for nothing.
        add("drawing", "search-drawing", "[\"topbar\",\"search\"]");
        const std::wstring drawing = L"test.search.drawing";
        manager.setEnabled({drawing});
        require(settled([&] { return fs::exists(root / "drawing" / "drawing.txt"); }), "drawing: it draws");
        manager.setStops({pluginStopKey(drawing, L"launcher:query")});
        manager.setSearch(L"secret"); // 6 characters.
        require(settled([&] { return find(drawing).state == PluginState::running; }), "drawing: drawn");
        manager.press(drawing, L"poke");
        require(settled([&] { return logged(L"poked") == 4; }), "drawing: a turn has passed");
        manager.setStops({});
        const auto after = manager.setSearch(L"ab");
        require(settled([&] { return title(drawing, after) == L"2"; }), "drawing: asked once allowed");
        manager.press(drawing, L"poke"); // Logs come in order: an earlier question would be in by now.
        require(settled([&] { return logged(L"poked") == 5; }) && logged(L"asked 6") == 0,
            "drawing: what was typed while it drew, after being stopped, did not reach it");
        manager.setSearch(L"");
        // Stopped, typed into and allowed again, all while it draws: it has seen none of the three.
        add("again", "search-drawing", "[\"topbar\",\"search\"]");
        const std::wstring again = L"test.search.again";
        manager.setEnabled({again});
        require(settled([&] { return fs::exists(root / "again" / "drawing.txt"); }), "again: it draws");
        manager.setStops({pluginStopKey(again, L"launcher:query")});
        manager.setSearch(L"hidden!"); // 7 characters, as one above: count from here.
        manager.setStops({});
        const auto earlier = logged(L"asked 7");
        require(settled([&] { return find(again).state == PluginState::running; }), "again: drawn");
        manager.press(again, L"poke");
        require(settled([&] { return logged(L"poked") == 6; }), "again: a turn has passed");
        const auto fresh = manager.setSearch(L"abc");
        require(settled([&] { return title(again, fresh) == L"3"; }), "again: what is typed afterwards is asked");
        manager.press(again, L"poke");
        require(settled([&] { return logged(L"poked") == 7; }) && logged(L"asked 7") == earlier,
            "again: what was typed while stopped did not reach it");
        manager.setSearch(L"");
        manager.setEnabled({both, only, failing});
        require(settled([&] { return find(failing).state == PluginState::running; }), "told: the others as before");
    }
    // Too late an answer is dropped without stopping the plugin, and the newest query is asked after it.
    manager.setEnabled({slow});
    require(settled([&] { return find(slow).state == PluginState::running; }), "slow runs");
    manager.setSearch(L"slow");
    Sleep(100);
    const auto later = manager.setSearch(L"ab");
    require(settled([&] { return title(slow, later) == L"2"; }) && find(slow).state == PluginState::running,
        "a slow plugin stays and answers the latest");

    manager.setSearch(L"");
    manager.setEnabled({bad, crashing, both});
    const bool started = settled([&] { return find(bad).state == PluginState::running &&
        find(crashing).state == PluginState::running && find(both).state == PluginState::running; });
    if (!started) for (const auto& each : manager.status()) // It has failed now and then, and the reason is not known.
        std::fprintf(stderr, "  %s: state %d, code %d, phase [%s], error [%s]\n", winrt::to_string(each.id).c_str(),
            static_cast<int>(each.state), static_cast<int>(each.code), winrt::to_string(each.phase).c_str(),
            winrt::to_string(each.error).c_str());
    require(started, "the broken ones start");
    const auto last = manager.setSearch(L"xy");
    require(settled([&] { return find(bad).state == PluginState::failed &&
        find(crashing).state == PluginState::failed; }), "invalid results and a crash stop only those");
    require(settled([&] { return title(both, last) == L"2"; }) && find(both).state == PluginState::running,
        "the others keep answering");
    require(!logged(L"abcde"), "the query is not logged");

    { // What a plugin asks to have drawn while it answers a search reaches its widget, whether that is on screen
      // then or comes back afterwards, as one that a window had covered does.
        fs::create_directories(root / "counting");
        fs::copy_file(testPlugin, root / "counting" / "plugin.exe", fs::copy_options::overwrite_existing);
        write(root / "counting" / "mode.txt", "search-widget");
        auto text = manifest("test.search.counting", "plugin.exe",
            declared + R"(,"widgets":[{"id":"seen","name":"Seen"}])");
        text.replace(text.find("[\"topbar\"]"), 10, "[\"topbar\",\"widget\",\"search\"]");
        write(root / "counting" / "plugin.json", text);
        const std::wstring counting = L"test.search.counting";
        manager.setSearch(L""); // Or what is in the box now would be asked of it as it starts.
        manager.setEnabled({counting});
        require(settled([&] { return find(counting).state == PluginState::running; }), "counting: it runs");
        const auto shows = [&](std::wstring_view wanted) {
            return settled([&] {
                const auto now = find(counting);
                return !now.widgets.empty() && now.widgets[0].view &&
                    now.widgets[0].view->children.at(0).text == wanted;
            });
        };
        manager.setWidgets({{counting, L"seen"}});
        require(shows(L"asked 0"), "counting: drawn");
        manager.setSearch(L"abc");
        require(shows(L"asked 1"), "counting: drawn again after a search while on screen");
        manager.setWidgets({});
        require(settled([&] { return find(counting).widgets.empty(); }), "counting: taken off");
        const auto away = manager.setSearch(L"abcd");
        require(settled([&] { return title(counting, away) == L"4"; }), "counting: asked while off screen");
        // What it asked to have drawn is taken up a moment later. The top bar, drawn again for the same request,
        // shows when that has been done with no widget to draw: one put back sooner would be drawn either way.
        require(settled([&] {
            const auto items = find(counting).items;
            return std::any_of(items.begin(), items.end(), [](const PluginItem& item) { return item.text == L"asked 2"; });
        }), "counting: the request is taken up while off screen");
        manager.setWidgets({{counting, L"seen"}});
        require(shows(L"asked 2"), "counting: what it was given while off screen is drawn when it comes back");
        manager.setWidgets({});
    }
}

// The manager runs exactly the enabled plugins, off the caller's thread, and says what became of each.
void checkManager(const fs::path& testPlugin, const fs::path& root) {
    for (const auto* mode : {"ok", "crash", "init-error", "ignore-shutdown", "orphan", "counting", "bad-items",
            "mixed", "widget"}) {
        fs::create_directories(root / mode);
        fs::copy_file(testPlugin, root / mode / "plugin.exe", fs::copy_options::overwrite_existing);
        write(root / mode / "mode.txt", mode);
        auto text = manifest(std::string("test.manager.") + mode);
        // A widget-only manifest remains valid at the host layer.
        if (std::string_view(mode) == "widget")
            text.replace(text.find("\"topbar\""), 8, "\"widget\"");
        write(root / mode / "plugin.json", text);
    }
    DWORD last = 0;
    {
        std::atomic<int> changes{};
        PluginManager manager(root, [&] { ++changes; }, quick());
        const auto find = [&](std::wstring_view id) -> std::optional<PluginStatus> {
            for (const auto& status : manager.status())
                if (status.id == id) return status;
            return std::nullopt;
        };
        const auto is = [&](std::wstring_view id, PluginState state) {
            const auto status = find(id);
            return status && status->state == state;
        };
        const auto settled = [](auto done) { // A first start can be slow under a virus scanner.
            for (int i = 0; i < 2000; ++i) {
                if (done()) return true;
                Sleep(10);
            }
            return false;
        };
        require(manager.status().empty() && changes == 0, "nothing runs until it is turned on");

        manager.setEnabled({L"test.manager.ok", L"test.manager.crash", L"test.manager.init-error",
            L"test.manager.absent", L"test.manager.ok"});
        require(settled([&] {
            return is(L"test.manager.ok", PluginState::running) && is(L"test.manager.crash", PluginState::failed) &&
                is(L"test.manager.init-error", PluginState::failed) && is(L"test.manager.absent", PluginState::failed);
        }), "manager: enabled plugins did not settle");
        require(manager.status().size() == 4 && manager.status()[0].id == L"test.manager.ok" && changes > 0,
            "manager: one status per id, in the enabled order");
        require(!find(L"test.manager.crash")->error.empty() && !find(L"test.manager.absent")->error.empty(),
            "manager: a failure has a reason");
        require(describePluginReason(find(L"test.manager.absent")->error) == L"使えるプラグインのフォルダーが見つかりません。",
            "manager: a missing plugin is explained");
        const auto shows = [&](std::wstring_view id, std::wstring_view text) {
            const auto status = find(id);
            return status && status->items.size() == 1 && status->items[0].text == text;
        };
        require(settled([&] { return shows(L"test.manager.ok", L"ok"); }), "manager: items were not asked for");

        // A plugin that dies on its own is noticed without anyone asking it for something.
        const DWORD first = find(L"test.manager.ok")->pid;
        const HANDLE victim = OpenProcess(PROCESS_TERMINATE, FALSE, first);
        require(victim && TerminateProcess(victim, 9), "manager: could not end the test plugin");
        CloseHandle(victim);
        require(settled([&] { return is(L"test.manager.ok", PluginState::failed); }) &&
            !find(L"test.manager.ok")->error.empty(), "manager: a dead plugin was not noticed");
        require(find(L"test.manager.ok")->items.empty(), "manager: a dead plugin still shows something");

        manager.retry();
        require(settled([&] { return is(L"test.manager.ok", PluginState::running); }) &&
            find(L"test.manager.ok")->pid != first, "manager: retry did not start it again");
        const DWORD second = find(L"test.manager.ok")->pid;

        // Its child keeps the output open, so only the process itself tells that it has gone.
        manager.setEnabled({L"test.manager.ok", L"test.manager.orphan"});
        require(settled([&] { return is(L"test.manager.orphan", PluginState::failed); }),
            "manager: an exit behind an open pipe was not noticed");

        // A press reaches the plugin, and what it asks to redraw is drawn again.
        manager.setEnabled({L"test.manager.ok", L"test.manager.counting", L"test.manager.bad-items"});
        require(settled([&] { return shows(L"test.manager.counting", L"0"); }) &&
            find(L"test.manager.counting")->items[0].type == PluginItemType::button, "manager: a button was not drawn");
        require(settled([&] { return is(L"test.manager.bad-items", PluginState::failed); }) &&
            find(L"test.manager.bad-items")->items.empty(), "manager: invalid items were not refused");
        manager.press(L"test.manager.counting", L"go");
        require(settled([&] { return shows(L"test.manager.counting", L"1"); }), "manager: a press did not arrive");
        manager.press(L"test.manager.bad-items", L"go"); // Not running: ignored.
        manager.press(L"test.manager.counting", L"go");
        require(settled([&] { return shows(L"test.manager.counting", L"2"); }), "manager: a second press did not arrive");

        // Every kind of item comes through, and a plugin without a top bar part is reported as unsupported.
        manager.setEnabled({L"test.manager.ok", L"test.manager.mixed", L"test.manager.widget"});
        require(settled([&] {
            const auto status = find(L"test.manager.mixed");
            return status && status->items.size() == 4;
        }), "manager: mixed items did not arrive");
        const auto mixed = find(L"test.manager.mixed")->items;
        require(mixed[0].type == PluginItemType::text && mixed[1].type == PluginItemType::icon &&
            mixed[2].type == PluginItemType::number && mixed[2].value == 42.5 && mixed[2].text == L"ms" &&
            mixed[2].color == RGB(0x20, 0xC0, 0x60) && mixed[3].type == PluginItemType::button,
            "manager: an item lost something on the way");
        require(settled([&] { return is(L"test.manager.widget", PluginState::failed); }) &&
            find(L"test.manager.widget")->items.empty(), "manager: a widget-only plugin was given a top bar part");

        const std::wstring peer = L"test.manager.ok", target = L"test.manager.mixed";
        const auto peerSurvives = [&] {
            const auto current = find(peer);
            return current && current->pid == second && !gone(second, 0);
        };
        DWORD firstHandles{}, peakHandles{};
        for (int cycle = 0; cycle < 6; ++cycle) {
            const auto previous = *find(target);
            manager.restart(target);
            require(settled([&] {
                const auto current = find(target);
                return current && current->state == PluginState::running && current->generation != previous.generation &&
                    current->pid != previous.pid;
            }) && gone(previous.pid), "manager: target generation was not replaced");
            require(peerSurvives(), "manager: restart changed a healthy peer");

            const auto restarted = find(target)->pid;
            manager.setEnabled({peer});
            require(settled([&] { return !find(target) && gone(restarted, 0); }), "manager: disabled process survived");
            manager.setEnabled({peer, target});
            require(settled([&] { return is(target, PluginState::running); }) && peerSurvives(),
                "manager: enabling the target changed a healthy peer");
            DWORD handles{};
            require(GetProcessHandleCount(GetCurrentProcess(), &handles) != FALSE, "manager: process handle count");
            if (cycle == 0) firstHandles = handles;
            peakHandles = std::max(peakHandles, handles);
        }
        require(peakHandles <= firstHandles + 4, "manager: handle count grew across plugin lifecycle cycles");
        std::cout << "Target restart/disable/enable cycles: 6; first/peak host handles: " << firstHandles << "/"
            << peakHandles << '\n';

        manager.setEnabled({L"test.manager.ignore-shutdown"});
        require(settled([&] { return is(L"test.manager.ignore-shutdown", PluginState::running); }) &&
            manager.status().size() == 1 && gone(second), "manager: turning a plugin off did not stop it");
        last = find(L"test.manager.ignore-shutdown")->pid;
    }
    require(gone(last), "manager: a plugin outlived the manager");
}

// A child signals when it has the request and waits for the test to let it answer.
class PluginGate {
    HANDLE reached_{}, release_{};
public:
    PluginGate() {
        const auto suffix = std::to_wstring(GetCurrentProcessId());
        const auto reachedName = L"Local\\LuardexPluginReached-" + suffix;
        const auto releaseName = L"Local\\LuardexPluginRelease-" + suffix;
        reached_ = CreateEventW(nullptr, FALSE, FALSE, reachedName.c_str());
        release_ = CreateEventW(nullptr, FALSE, FALSE, releaseName.c_str());
        require(reached_ && release_ && SetEnvironmentVariableW(L"LUARDEX_TEST_REACHED", reachedName.c_str()) &&
            SetEnvironmentVariableW(L"LUARDEX_TEST_RELEASE", releaseName.c_str()), "gate events");
    }
    ~PluginGate() {
        SetEnvironmentVariableW(L"LUARDEX_TEST_REACHED", nullptr);
        SetEnvironmentVariableW(L"LUARDEX_TEST_RELEASE", nullptr);
        CloseHandle(release_);
        CloseHandle(reached_);
    }
    PluginGate(const PluginGate&) = delete;
    PluginGate& operator=(const PluginGate&) = delete;
    bool reached(DWORD ms) const {
        const auto result = WaitForSingleObject(reached_, ms);
        require(result != WAIT_FAILED, "waiting for a plugin gate");
        return result == WAIT_OBJECT_0;
    }
    void resume() const { require(SetEvent(release_), "release slow plugin"); }
};

void checkIndependent(const fs::path& program, const fs::path& root) {
    const auto prepare = [&](const std::string& mode) {
        const auto folder = root / mode;
        fs::create_directories(folder);
        fs::copy_file(program, folder / "plugin.exe", fs::copy_options::overwrite_existing);
        write(folder / "mode.txt", mode);
        write(folder / "plugin.json", manifest("test.independent." + mode));
    };
    for (const auto* mode : {"gated-init", "gated-render", "counting"}) prepare(mode);
    const PluginGate gate;

    auto limits = quick();
    limits.startMs = limits.requestMs = 12000;
    const std::wstring healthy = L"test.independent.counting";
    PluginManager manager(root, [] {}, limits);
    for (const std::wstring slow : {L"test.independent.gated-init", L"test.independent.gated-render"}) {
        manager.setEnabled({slow, healthy});
        require(gate.reached(6000), "slow child did not reach its gate");
        const auto status = [&](std::wstring_view id) {
            for (const auto& item : manager.status()) if (item.id == id) return item;
            return PluginStatus{};
        };
        const auto shows = [&](std::wstring_view text) {
            const auto view = status(healthy);
            return view.items.size() == 1 && view.items[0].text == text;
        };
        require(eventually([&] { return shows(L"0"); }), "healthy initial render before slow release");
        const auto original = status(healthy);
        manager.press(healthy, L"go", original.generation);
        require(eventually([&] { return shows(L"1"); }), "healthy action before slow release");
        manager.restart(healthy);
        require(eventually([&] { return shows(L"0") && status(healthy).generation != original.generation; }),
            "target restart before slow release");
        const auto restarted = status(healthy);
        require(restarted.pid != original.pid && gone(original.pid), "target process replaced");
        manager.press(healthy, L"go", original.generation);
        manager.press(healthy, L"unlisted", restarted.generation);
        manager.press(healthy, L"go", restarted.generation);
        require(eventually([&] { return shows(L"1"); }), "only current, drawn action is delivered");
        manager.setEnabled({slow});
        require(eventually([&] { return gone(restarted.pid, 0); }), "healthy disable before slow release");
        gate.resume();
        require(eventually([&] { return status(slow).state == PluginState::running; }), "slow child resumed");
    }
    manager.quit();
}


// Media and the program in front reach only a plugin that declares them, the newest at most four times a second.
void checkEvents(const fs::path& testPlugin, const fs::path& root) {
    const auto plugins = root / "plugins";
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto prepare = [&](const std::string& id, const std::string& declaration) {
        const auto folder = plugins / id;
        fs::create_directories(folder);
        fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
        write(folder / "mode.txt", "events");
        write(folder / "plugin.json", manifest(id, "plugin.exe", declaration));
        const auto loaded = loadPluginManifest(folder);
        require(loaded.manifest.has_value(), "events: manifest");
        return *loaded.manifest;
    };
    const auto hears = prepare("test.events.both", R"(,"permissions":["events:media","events:window","events:power","events:display","events:network","events:apps","events:weather"])");
    const auto deaf = prepare("test.events.none", "");
    const auto powered = prepare("test.events.power", R"(,"permissions":["events:power"])");
    const auto hash = PluginEntryFile(hears.entry).sha256();
    require(approvePlugin(profile, hears, hash) && approvePlugin(profile, deaf, PluginEntryFile(deaf.entry).sha256()) &&
        approvePlugin(profile, powered, PluginEntryFile(powered.entry).sha256()),
        "events: approved");

    // An approval given while the confirmation said that these are not sent is asked again.
    const auto record = profile / "plugin-approvals" / "test.events.both.json";
    std::string saved;
    {
        std::ifstream input(record, std::ios::binary);
        saved.assign(std::istreambuf_iterator<char>(input), {});
    }
    const auto at = saved.find("\"version\":2");
    require(at != std::string::npos, "events: the approval records version 2");
    auto old = saved;
    old.replace(at, 11, "\"version\":1");
    write(record, old);
    require(!pluginApproved(profile, hears, hash), "events: an earlier approval does not cover delivery");
    require(approvePlugin(profile, hears, hash) && pluginApproved(profile, hears, hash), "events: approved again");
    { // The weather tells roughly where the user is: it is asked for by name, and adding it asks again.
        require(describePluginDeclaration(hears).find(L"都市の名前") != std::wstring::npos,
            "events: the confirmation says what the weather tells");
        auto without = hears;
        std::erase(without.permissions, L"events:weather");
        const auto other = root / "weather-approval";
        require(approvePlugin(other, without, hash) && pluginApproved(other, without, hash) &&
            !pluginApproved(other, hears, hash), "events: the weather added to an approved plugin asks again");
    }

    std::mutex mutex;
    std::vector<std::pair<std::wstring, std::wstring>> lines;
    std::atomic<bool> told = false;
    PluginManager manager(plugins, [&] { told = true; }, quick(), [&](const std::wstring& id, const std::wstring& line) {
        std::lock_guard lock(mutex);
        lines.emplace_back(id, line);
    }, profile);
    const auto got = [&](std::wstring_view line) {
        std::lock_guard lock(mutex);
        return std::any_of(lines.begin(), lines.end(), [&](const auto& each) { return each.second == line; });
    };
    const auto count = [&](std::wstring_view prefix) {
        std::lock_guard lock(mutex);
        return std::count_if(lines.begin(), lines.end(), [&](const auto& each) { return each.second.starts_with(prefix); });
    };
    require(!manager.wantsForeground(), "events: nothing is asked for before a plugin runs");
    manager.setForeground(L"early.exe"); // Nobody is listening, so it is not kept.
    require(!manager.wantsNetwork() && !manager.wantsApps(), "events: no watching before a plugin runs");
    manager.setNetwork({L"none", true});
    manager.setApps({L"early.exe"});
    manager.setMedia({true, L"Song", L"Singer"});
    manager.setPower({L"battery", 80, 0});
    manager.setDisplay({2, 1920, 1080, 150});
    PluginWeather weather;
    weather.available = true;
    weather.city = L"Testville";
    weather.temperature = 20;
    weather.days = {{L"2000-01-01", 23, 15, 1}};
    weather.hours = {{L"13:00", 21, 2}, {L"14:00", 22, 3}};
    manager.setWeather(weather);
    manager.setEnabled({L"test.events.both", L"test.events.none", L"test.events.power"});
    require(eventually([&] { return got(L"media playing Song / Singer") && manager.wantsForeground(); }),
        "events: a plugin that starts is told what is playing");
    require(eventually([&] { return got(L"power battery 80 0") && got(L"screens 2 1920x1080 150"); }),
        "events: and the power and the screens");
    manager.setPower({L"ac", -1, 1}); // Back from sleep, on a machine without a battery.
    require(eventually([&] { return got(L"power ac -1 1"); }), "events: a resume is not missed");
    manager.setDisplay({1, 2560, 1440, 100});
    require(eventually([&] { return got(L"screens 1 2560x1440 100"); }), "events: the screens changed");
    require(eventually([&] { return got(L"weather Testville 20 1+2"); }), "events: a plugin that starts is told the weather");
    weather.stale = true;
    manager.setWeather(weather);
    require(eventually([&] { return got(L"weather Testville 20 1+2 stale"); }), "events: the weather changed");
    manager.setWeather({});
    require(eventually([&] { return got(L"weather none"); }), "events: no weather");

    require(manager.wantsNetwork() && manager.wantsApps() && count(L"net ") == 0 && count(L"programs ") == 0,
        "events: the network and programs from before are not kept");
    require(manager.needsNetwork() && manager.needsApps(), "events: a first reading is needed");
    manager.setNetwork({L"internet", false});
    manager.setApps({L"C:\\Folder\\zeta.exe", L"alpha.exe", L"", L"D:\\alpha.exe"});
    require(eventually([&] { return got(L"net internet free") && got(L"programs alpha.exe;zeta.exe;"); }),
        "events: the network, and each program once without its folder");
    require(!manager.needsNetwork() && !manager.needsApps(), "events: no further reading for a redraw");
    const auto listed = count(L"programs ");
    manager.setApps({L"zeta.exe", L"alpha.exe"}); // The same programs, in another order.
    manager.setNetwork({L"local", true});
    require(eventually([&] { return got(L"net local metered"); }), "events: the network changed");
    require(count(L"programs ") == listed, "events: an unchanged list is not sent again");
    manager.setApps({L"alpha.exe"});
    require(eventually([&] { return got(L"programs alpha.exe;"); }), "events: a program that left");
    {
        std::vector<std::wstring> many;
        for (int i = 0; i < 100; ++i) many.push_back(L"p" + std::to_wstring(100 + i) + L".exe");
        require(pluginAppNames(many).size() == pluginAppMax &&
            pluginAppsEvent(many).GetNamedArray(L"apps").Size() == pluginAppMax, "events: a long list is cut");
    }
    {
        const std::wstring prefix(128,L'a');
        const std::wstring shortName(127,L'b');
        const auto apps=pluginAppsEvent({L"C:\\First\\"+prefix+L"1.exe",prefix+L"2.exe",
            shortName+L"\U0001F600.exe",L"z.exe"}).GetNamedArray(L"apps");
        require(apps.Size()==3&&apps.GetStringAt(0)==winrt::hstring(prefix)&&
            apps.GetStringAt(1)==winrt::hstring(shortName)&&apps.GetStringAt(2)==L"z.exe",
            "events: names are unique after shortening and never end in half a surrogate pair");
        std::vector<std::wstring> crowded;
        for(unsigned i=0;i<pluginAppMax;++i)crowded.push_back(prefix+std::to_wstring(i));
        crowded.push_back(L"z.exe");
        const auto names=pluginAppNames(crowded);
        require(names==std::vector<std::wstring>{prefix,L"z.exe"}, "events: duplicates do not fill the list");
    }
    require(count(L"app ") == 0, "events: a program from before is not kept");

    manager.setForeground(L"editor.exe");
    require(eventually([&] { return got(L"app editor.exe"); }), "events: the program in front");
    const auto before = count(L"app ");
    const auto started = GetTickCount64();
    for (int i = 0; i < 60; ++i) {
        manager.setForeground(L"app" + std::to_wstring(i) + L".exe");
        Sleep(10);
    }
    require(eventually([&] { return got(L"app app59.exe"); }), "events: the last program is delivered");
    const auto most = static_cast<std::ptrdiff_t>((GetTickCount64() - started) / 250 + 1);
    require(count(L"app ") - before <= most, "events: at most four programs a second");

    manager.setMedia({false, L"Song", L"Singer"});
    require(eventually([&] { return got(L"media paused Song / Singer"); }), "events: paused");
    manager.setMedia({false, L"", L""});
    require(eventually([&] { return got(L"media none  / "); }), "events: nothing playing");
    {
        std::lock_guard lock(mutex);
        require(std::none_of(lines.begin(), lines.end(), [](const auto& each) { return each.first == L"test.events.none"; }),
            "events: nothing reaches a plugin without the permissions");
        require(std::none_of(lines.begin(), lines.end(), [](const auto& each) {
            return each.first == L"test.events.power" && !each.second.starts_with(L"power ");
        }), "events: a plugin that asks for the power alone is told nothing else");
        require(std::any_of(lines.begin(), lines.end(), [](const auto& each) {
            return each.first == L"test.events.power" && each.second == L"power ac -1 1";
        }), "events: and it is told the power");
    }
    // As the application does it: it looks when it is told of a change, and at no other time. At once, because the
    // first change is told while the plugin still runs.
    require(manager.wantsNetwork(), "events: the network is still asked for");
    bool watching = true;
    told = false;
    manager.setEnabled({});
    for (const auto until = GetTickCount64() + 10000; watching && GetTickCount64() < until; SwitchToThread())
        if (told.exchange(false)) watching = manager.wantsNetwork();
    require(!watching, "events: the end of the last one that asks for the network is told");
    require(eventually([&] { return !manager.wantsForeground() && !manager.wantsNetwork() && !manager.wantsApps(); }),
        "events: not asked for once it stops");

    require(pluginForegroundEvent(L"C:\\Folder\\tool.exe").GetNamedString(L"app") == L"tool.exe",
        "events: a folder is not passed on");
    const auto media = pluginMediaEvent({true, std::wstring(199, L'a') + L"\xD83C\xDFB5", L"line\r\nbreak"});
    require(media.GetNamedString(L"title").size() == 199 && media.GetNamedString(L"artist") == L"line  break",
        "events: long text is cut between characters, without control characters");
}
// What waits for a plugin that is not reading goes with the permission it needs. The rest arrives, in order.
void checkQueuedStops(const fs::path& testPlugin, const fs::path& root) {
    const auto folder = root / "queued";
    fs::create_directories(folder);
    fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
    write(folder / "mode.txt", "gated-event");
    write(folder / "plugin.json", R"({"manifestVersion":1,"apiVersion":0,"id":"test.stop.queued","name":"Queued",
        "version":"1.0.0","entry":"plugin.exe","contributes":["topbar","search"],
        "permissions":["launcher:query","events:media","events:window"]})");
    const auto loaded = loadPluginManifest(folder);
    require(loaded.manifest.has_value(), "queued: manifest");
    const PluginGate gate;
    PluginProcess plugin(*loaded.manifest, quick());
    require(plugin.start(), "queued: start");
    const auto window = [&](const wchar_t* app) {
        JsonObject data;
        data.SetNamedValue(L"app", JsonValue::CreateStringValue(app));
        return plugin.sendEvent(L"window.foreground", data);
    };
    const auto media = [&](const std::wstring& title) {
        JsonObject data;
        data.SetNamedValue(L"state", JsonValue::CreateStringValue(L"playing"));
        data.SetNamedValue(L"title", JsonValue::CreateStringValue(title));
        data.SetNamedValue(L"artist", JsonValue::CreateStringValue(L"x"));
        return plugin.sendEvent(L"media.changed", data);
    };
    std::vector<std::wstring> lines;
    const auto logged = [&](std::wstring_view line) {
        for (auto& each : plugin.takeLog()) lines.push_back(std::move(each));
        return std::find(lines.begin(), lines.end(), line) != lines.end();
    };
    require(window(L"first.exe") && gate.reached(6000), "queued: the plugin stops reading");
    // Far more than the pipe holds, so that what follows waits here.
    require(media(std::wstring(40000, L'm')) && window(L"secret.exe") && plugin.sendSearch(L"typed", 1) && media(L"after") &&
        window(L"secret2.exe"), "queued: more is sent");
    const auto sent = plugin.traffic().sent;
    plugin.withhold({L"events:window", L"launcher:query"});
    require(plugin.traffic().sent + 3 == sent, "queued: what is dropped does not count as sent");
    gate.resume();
    require(eventually([&] { return logged(L"media playing after / x"); }), "queued: the rest arrives");
    require(logged(L"app first.exe") && !logged(L"app secret.exe") && !logged(L"asked"),
        "queued: what was stopped before it was written does not");
    plugin.withhold({});
    require(plugin.sendSearch(L"again", 2) && eventually([&] { return plugin.takeSearch().has_value(); }),
        "queued: a question that was dropped is not waited for");
    require(window(L"later.exe") && eventually([&] { return logged(L"app later.exe"); }) && !logged(L"app secret2.exe"),
        "queued: allowed again, only what is new arrives");
}

// What the user stopped is not sent: not when a plugin starts, not on a change, not after it is started again. The
// approval and the declaration stay as they are.
void checkStops(const fs::path& testPlugin, const fs::path& root) {
    const auto plugins = root / "plugins";
    const auto profile = profileDirectory(root, DataProfile::development);
    // How the test plugin writes what it received in one round; each round says something else.
    struct Kind { std::wstring_view permission, prefix; std::wstring (*line)(int); };
    static constexpr Kind table[]{
        {L"events:theme", L"theme ", [](int round) { return std::wstring(round % 2 ? L"theme light" : L"theme dark"); }},
        {L"events:media", L"media ", [](int round) { return L"media playing R" + std::to_wstring(round) + L" / x"; }},
        {L"events:window", L"app ", [](int round) { return L"app r" + std::to_wstring(round) + L".exe"; }},
        {L"events:power", L"power ", [](int round) { return L"power battery " + std::to_wstring(round) + L" 0"; }},
        {L"events:display", L"screens ", [](int round) { return L"screens 1 1920x1080 " + std::to_wstring(100 + round); }},
        {L"events:network", L"net ", [](int round) { return std::wstring(round % 2 ? L"net internet free" : L"net local free"); }},
        {L"events:apps", L"programs ", [](int round) { return L"programs r" + std::to_wstring(round) + L".exe;"; }},
        {L"events:weather", L"weather ", [](int round) { return L"weather City" + std::to_wstring(round) + L" 20 0+0"; }},
    };
    std::vector<Kind> kinds;
    std::string declared = ",\"permissions\":[";
    for (const auto& kind : pluginEventKinds()) { // A new kind of event fails here until it has a row.
        const auto row = std::find_if(std::begin(table), std::end(table),
            [&](const Kind& each) { return each.permission == kind.permission; });
        require(row != std::end(table), "stops: every kind of event is checked");
        kinds.push_back(*row);
        declared += (declared.back() == '[' ? "\"" : ",\"") + winrt::to_string(kind.permission) + "\"";
    }
    declared += "]";
    require(kinds.size() == pluginMaxRunning, "stops: one plugin for each kind still fits");

    // Plugin i has kind i stopped and declares every one.
    std::vector<std::wstring> ids, stops;
    std::vector<PluginManifest> manifests;
    const auto prepare = [&](const std::string& id, const std::string& permissions) {
        const auto folder = plugins / id;
        fs::create_directories(folder);
        fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
        write(folder / "mode.txt", "events");
        write(folder / "plugin.json", manifest(id, "plugin.exe", permissions));
        const auto loaded = loadPluginManifest(folder);
        require(loaded.manifest &&
            approvePlugin(profile, *loaded.manifest, PluginEntryFile(loaded.manifest->entry).sha256()), "stops: approved");
        return *loaded.manifest;
    };
    for (size_t i = 0; i < kinds.size(); ++i) {
        const auto id = "test.stop.k" + std::to_string(i);
        manifests.push_back(prepare(id, declared));
        ids.push_back(manifests.back().id);
        stops.push_back(pluginStopKey(ids.back(), kinds[i].permission));
    }
    require(pluginStoppedPermissions(stops, ids[1]) == std::vector<std::wstring>{std::wstring(kinds[1].permission)} &&
        pluginStoppedPermissions(stops, L"test.stop.k").empty(), "stops: each is of its own plugin");

    { // The process on its own, without the manager in front of it: each kind, by the name of its event.
        PluginProcess plugin(manifests.front(), quick());
        require(plugin.start(), "stops: the process starts");
        for (const auto& stopped : pluginEventKinds()) {
            plugin.withhold({std::wstring(stopped.permission)});
            for (const auto& kind : pluginEventKinds())
                require(plugin.sendEvent(kind.event, JsonObject{}) == (kind.permission != stopped.permission),
                    "stops: the process withholds exactly " + winrt::to_string(stopped.permission));
        }
    }

    std::mutex mutex;
    std::vector<std::pair<std::wstring, std::wstring>> lines;
    std::atomic<int> changes{};
    PluginManager manager(plugins, [&] { ++changes; }, quick(), [&](const std::wstring& id, const std::wstring& line) {
        std::lock_guard lock(mutex);
        lines.emplace_back(id, line);
    }, profile);
    const auto count = [&](std::wstring_view id, std::wstring_view prefix) {
        std::lock_guard lock(mutex);
        return std::count_if(lines.begin(), lines.end(),
            [&](const auto& each) { return each.first == id && each.second.starts_with(prefix); });
    };
    const auto publish = [&](int round) {
        manager.setTheme({round % 2 != 0, false, RGB(1, 2, 3)});
        manager.setMedia({true, L"R" + std::to_wstring(round), L"x"});
        manager.setForeground(L"r" + std::to_wstring(round) + L".exe");
        manager.setPower({L"battery", round, 0});
        manager.setDisplay({1, 1920, 1080, 100 + round});
        manager.setNetwork({round % 2 ? L"internet" : L"local", false});
        manager.setApps({L"r" + std::to_wstring(round) + L".exe"});
        PluginWeather weather;
        weather.available = true;
        weather.city = L"City" + std::to_wstring(round);
        weather.temperature = 20;
        manager.setWeather(weather);
    };
    // How often each plugin has had each line of a round, to tell a new one from the same words of an earlier one.
    const auto seen = [&](int round) {
        std::vector<std::ptrdiff_t> counts;
        for (const auto& id : ids)
            for (const auto& kind : kinds) counts.push_back(count(id, kind.line(round)));
        return counts;
    };
    // Each plugin has had this round, anew, of everything it has not had stopped.
    const auto arrived = [&](int round, const std::vector<std::ptrdiff_t>& had) {
        const auto missing = [&](bool say) {
            bool any = false;
            for (size_t i = 0; i < ids.size(); ++i)
                for (size_t j = 0; j < kinds.size(); ++j) {
                    if (i == j || count(ids[i], kinds[j].line(round)) > had[i * kinds.size() + j]) continue;
                    if (say) std::printf("round %d: plugin %zu has not had %ls\n", round, i, kinds[j].line(round).c_str());
                    any = true;
                }
            return any;
        };
        if (eventually([&] { return !missing(false); })) return true;
        missing(true); // Which of the plugins and kinds, to tell a slow machine from a lost delivery.
        return false;
    };
    const auto next = [&](int round) {
        const auto had = seen(round);
        publish(round);
        return arrived(round, had);
    };
    const auto leaked = [&] {
        for (size_t i = 0; i < ids.size(); ++i)
            if (count(ids[i], kinds[i].prefix)) return true;
        return false;
    };
    const auto running = [&] {
        const auto all = manager.status();
        return all.size() == ids.size() && std::all_of(all.begin(), all.end(),
            [](const PluginStatus& status) { return status.state == PluginState::running; });
    };
    manager.setStops(stops);
    publish(1); // Held until a plugin starts, but for what is only kept while one listens.
    const auto none = seen(1);
    manager.setEnabled(ids);
    require(eventually(running), "stops: they run");
    require(eventually([&] { return manager.wantsForeground() && manager.wantsNetwork() && manager.wantsApps(); }),
        "stops: others still want what one has stopped");
    publish(1);
    require(arrived(1, none), "stops: the rest arrives as a plugin starts");
    require(next(2), "stops: and on a change");
    // The theme goes last in a pass: a round after it shows that none of the earlier one was on its way.
    require(next(3), "stops: a third round");
    require(!leaked(), "stops: nothing stopped arrived, at the start or on a change");

    const auto again = seen(3);
    std::vector<DWORD> before;
    for (const auto& status : manager.status()) before.push_back(status.pid);
    for (const auto& id : ids) manager.restart(id);
    require(eventually([&] { // One reading: between two, the old ones could still count as running.
        const auto all = manager.status();
        if (all.size() != before.size()) return false;
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].state != PluginState::running || all[i].pid == before[i]) return false;
        return true;
    }), "stops: started again, still approved");
    require(eventually([&] { return manager.wantsForeground() && manager.wantsNetwork() && manager.wantsApps(); }),
        "stops: and listening again");
    publish(3); // What is only kept while one listens went with the processes, as the application gives it again.
    require(arrived(3, again), "stops: told again after a restart");
    require(next(4), "stops: and on a change after it");
    require(!leaked(), "stops: nothing stopped arrived after a restart");
    for (size_t i = 0; i < ids.size(); ++i)
        require(pluginApproved(profile, manifests[i], PluginEntryFile(manifests[i].entry).sha256()) &&
            manifests[i].permissions.size() == kinds.size(), "stops: the approval and the declaration stay");

    manager.setStops({});
    require(eventually([&] {
        for (size_t i = 0; i < ids.size(); ++i)
            if (!count(ids[i], kinds[i].line(4))) return false;
        return true;
    }), "stops: allowed again, what is held arrives");
    require(next(5), "stops: and changes");
    for (size_t i = 0; i < ids.size(); ++i)
        require(count(ids[i], kinds[i].line(4)) == 1 && eventually([&] { return count(ids[i], kinds[i].line(5)) == 1; }),
            "stops: what was held arrived once, and what follows");

    // Stopped and allowed again with nothing new in between: the plugin is told what is there now, once. It had
    // the same value before the stop, so this is not one that a change would bring.
    const auto resent = [&](const std::vector<std::ptrdiff_t>& had, const std::string& what) {
        const auto missing = [&](bool say) { // Each kind that did not come, not only the first.
            bool any = false;
            for (size_t i = 0; i < ids.size(); ++i) {
                if (count(ids[i], kinds[i].line(5)) > had[i * kinds.size() + i]) continue;
                if (say) std::printf("%ls was not told again\n", std::wstring(kinds[i].permission).c_str());
                any = true;
            }
            return any;
        };
        if (!eventually([&] { return !missing(false); })) missing(true);
        require(!missing(false), what + ": the value that is there arrives again");
        const auto now = seen(5);
        for (size_t i = 0; i < ids.size(); ++i)
            for (size_t j = 0; j < kinds.size(); ++j)
                require(now[i * kinds.size() + j] == had[i * kinds.size() + j] + (i == j ? 1 : 0),
                    what + ": once, and only what was stopped");
    };
    auto had5 = seen(5);
    auto noticed = changes.load();
    manager.setStops(stops);
    require(eventually([&] { return changes.load() >= noticed + static_cast<int>(ids.size()); }),
        "stops: each has taken the stop");
    manager.setStops({});
    resent(had5, "stops: allowed again with nothing new");
    had5 = seen(5);
    manager.setStops(stops); // Undone before a busy plugin would have looked.
    manager.setStops({});
    resent(had5, "stops: stopped and allowed at once");

    // Stopped while running: the next change stays here.
    manager.setStops(stops);
    std::vector<std::ptrdiff_t> had;
    for (size_t i = 0; i < ids.size(); ++i) had.push_back(count(ids[i], kinds[i].prefix));
    require(next(6), "stops: the rest goes on");
    require(next(7), "stops: a round after it");
    for (size_t i = 0; i < ids.size(); ++i)
        require(count(ids[i], kinds[i].prefix) == had[i], "stops: stopped while running, nothing more arrives");

    // The only one that listens: what is stopped is no longer asked for, read or kept.
    manager.setEnabled({});
    require(eventually([&] { return !manager.wantsForeground() && !manager.wantsNetwork() && !manager.wantsApps(); }),
        "stops: nothing is asked for once they stop");
    const auto sole = prepare("test.stop.sole", R"(,"permissions":["events:window","events:network","events:apps"])").id;
    manager.setStops({});
    manager.setEnabled({sole});
    require(eventually([&] { return manager.wantsForeground() && manager.wantsNetwork() && manager.wantsApps(); }),
        "stops: the only listener is asked for");
    manager.setForeground(L"first.exe");
    require(eventually([&] { return count(sole, L"app first.exe") == 1; }), "stops: and told");
    const auto told = changes.load();
    manager.setStops({pluginStopKey(sole, L"events:window"), pluginStopKey(sole, L"events:network"),
        pluginStopKey(sole, L"events:apps")});
    require(eventually([&] { return !manager.wantsForeground() && !manager.wantsNetwork() && !manager.wantsApps() &&
        !manager.needsNetwork() && !manager.needsApps(); }), "stops: the only listener stopped, nothing is asked for");
    require(eventually([&] { return changes.load() > told; }), "stops: and the application is told of it");
    manager.setForeground(L"secret.exe");
    const auto allowed = changes.load();
    manager.setStops({});
    require(eventually([&] { return manager.wantsForeground() && manager.needsNetwork() && manager.needsApps() &&
        changes.load() > allowed; }), "stops: allowed again, a first reading is asked for");
    manager.setForeground(L"second.exe");
    require(eventually([&] { return count(sole, L"app second.exe") == 1; }), "stops: told what is in front now");
    require(count(sole, L"app secret.exe") == 0, "stops: what was in front while stopped is not told");
    // With no other listener the values are dropped, and the application reads them anew: the same ones are told.
    const auto give = [&] {
        manager.setForeground(L"second.exe");
        manager.setNetwork({L"local", true});
        manager.setApps({L"same.exe"});
    };
    give();
    require(eventually([&] { return count(sole, L"net local") == 1 && count(sole, L"programs same.exe;") == 1; }),
        "stops: the only listener has its values");
    manager.setStops({pluginStopKey(sole, L"events:window"), pluginStopKey(sole, L"events:network"),
        pluginStopKey(sole, L"events:apps")});
    require(eventually([&] { return !manager.wantsForeground() && !manager.wantsNetwork() && !manager.wantsApps(); }),
        "stops: stopped once more");
    manager.setStops({});
    require(eventually([&] { return manager.wantsForeground() && manager.needsNetwork() && manager.needsApps(); }),
        "stops: a reading is asked for again");
    give();
    require(eventually([&] { return count(sole, L"app second.exe") == 2 && count(sole, L"net local") == 2 &&
        count(sole, L"programs same.exe;") == 2; }), "stops: the same values are told again after a stop");
    manager.setEnabled({});
}
// What a plugin gets of the forecast the application holds.
void checkWeather() {
    Forecast forecast;
    require(!pluginWeather(true, forecast).available, "weather: nothing has arrived");
    forecast.notFound = true;
    const auto missing = pluginWeatherEvent(pluginWeather(true, forecast));
    require(!missing.GetNamedBoolean(L"available") && missing.GetNamedBoolean(L"notFound") && missing.Size() == 2,
        "weather: an unknown location is reported without its name");
    require(pluginWeatherEvent(pluginWeather(false, forecast)).Size() == 1, "weather: no error is sent while disabled");
    forecast.notFound = false;
    forecast.place = L"Test city\r\n";
    forecast.current = L"20°";
    forecast.updated = L"2000-01-02 03:04";
    forecast.fetched = 946782240;
    forecast.observation.temperature = 20;
    forecast.observation.code = 3;
    for (int i = 0; i < 10; ++i) forecast.days.push_back({L"2000-01-0" + std::to_wstring(i), 25, 15, 1, 0});
    for (int i = 0; i < 10; ++i) forecast.hours.push_back({L"0" + std::to_wstring(i) + L":00", {21, 2}});
    const auto unused = pluginWeatherEvent(pluginWeather(false, forecast));
    require(!unused.GetNamedBoolean(L"available") && unused.Size() == 1, "weather: not in use, so nothing but that");

    const auto sent = pluginWeatherEvent(pluginWeather(true, forecast));
    require(sent.GetNamedBoolean(L"available") && !sent.GetNamedBoolean(L"stale") &&
        sent.GetNamedString(L"city") == L"Test city  " && sent.GetNamedString(L"updated") == L"2000-01-02 03:04" &&
        sent.GetNamedNumber(L"fetched") == 946782240 && sent.GetNamedNumber(L"temperature") == 20 &&
        sent.GetNamedNumber(L"code") == 3, "weather: the reading");
    require(sent.GetNamedArray(L"days").Size() == 7 && sent.GetNamedArray(L"hours").Size() == 8 &&
        sent.GetNamedArray(L"days").GetObjectAt(0).GetNamedString(L"date") == L"2000-01-00" &&
        sent.GetNamedArray(L"days").GetObjectAt(0).GetNamedNumber(L"high") == 25 &&
        sent.GetNamedArray(L"days").GetObjectAt(0).GetNamedNumber(L"low") == 15 &&
        sent.GetNamedArray(L"hours").GetObjectAt(1).GetNamedString(L"time") == L"01:00" &&
        sent.GetNamedArray(L"hours").GetObjectAt(1).GetNamedNumber(L"temperature") == 21,
        "weather: at most a week and eight hours");

    // What no place has, or what is not a time, is left out.
    forecast.place = std::wstring(99, L'a') + L"\xD83C\xDFB5";
    forecast.updated = L"yesterday";
    forecast.fetched = -5;
    forecast.observation.temperature = 101;
    forecast.observation.code = 100;
    forecast.days = {{L"2000-01-02", -101, -100, -1, 0}, {L"2000/01/03", 1, 1, 1, 0}};
    forecast.hours = {{L"1:00", {5, 1}}, {L"23:00", {100, 99}}};
    forecast.stale = true;
    const auto odd = pluginWeatherEvent(pluginWeather(true, forecast));
    require(odd.GetNamedString(L"city").size() == 99 && odd.GetNamedBoolean(L"stale") && !odd.HasKey(L"updated") &&
        !odd.HasKey(L"fetched") && !odd.HasKey(L"temperature") && !odd.HasKey(L"code"), "weather: unfit values");
    const auto days = odd.GetNamedArray(L"days"), hours = odd.GetNamedArray(L"hours");
    require(days.Size() == 1 && !days.GetObjectAt(0).HasKey(L"high") && days.GetObjectAt(0).GetNamedNumber(L"low") == -100 &&
        !days.GetObjectAt(0).HasKey(L"code") && hours.Size() == 1 &&
        hours.GetObjectAt(0).GetNamedNumber(L"temperature") == 100, "weather: unfit days and hours");
}
// A plugin that only has quick actions runs when one is used, says how it went and is ended afterwards.
void checkQuickActions(const fs::path& testPlugin, const fs::path& root) {
    const auto plugins = root / "plugins";
    const auto profile = profileDirectory(root, DataProfile::development);
    const auto folder = plugins / "test.quick";
    fs::create_directories(folder);
    fs::copy_file(testPlugin, folder / "plugin.exe", fs::copy_options::overwrite_existing);
    write(folder / "mode.txt", "gated-quick");
    const std::string declared = R"(,"quickActions":[{"id":"slow","label":"Slow","glyph":"\uE768"},
        {"id":"no","label":"No","description":"Refuses"},{"id":"fail","label":"Fail"},{"id":"crash","label":"Crash"}])";
    const auto only = [&](const std::string& extra) {
        return "{\"manifestVersion\":1,\"apiVersion\":0,\"name\":\"Quick\",\"version\":\"1.0.0\",\"id\":\"test.quick\","
            "\"entry\":\"plugin.exe\"" + extra + "}";
    };
    write(folder / "plugin.json", only(declared));
    const auto loaded = loadPluginManifest(folder);
    require(loaded.manifest.has_value(), "quick: manifest");
    const auto& manifest = *loaded.manifest;
    require(manifest.quickActions.size() == 4 && manifest.quickActions[0].glyph == 0xE768 &&
        manifest.quickActions[1].description == L"Refuses" && manifest.onDemand() && pluginRunnable(manifest),
        "quick: declaration");
    require(describePluginDeclaration(manifest).ends_with(
        L"\nクイックアクション（ランチャーから実行）: Slow、No、Fail、Crash"), "quick: the labels are approved");
    for (const auto* bad : {R"(,"quickActions":{})", R"(,"quickActions":[{"id":"a"}])",
        R"(,"quickActions":[{"id":"A","label":"x"}])", R"(,"quickActions":[{"id":"a","label":"x","glyph":"x"}])",
        R"(,"quickActions":[{"id":"a","label":"x"},{"id":"a","label":"y"}])",
        R"(,"quickActions":[{"id":"a","label":"x"},{"id":"b","label":"x"},{"id":"c","label":"x"},{"id":"d","label":"x"},{"id":"e","label":"x"}])"})
        require(!parsePluginManifest(only(bad), folder).manifest, "quick: a bad declaration was accepted");

    const auto hash = PluginEntryFile(manifest.entry).sha256();
    auto renamed = manifest;
    renamed.quickActions[0].label = L"Other";
    require(approvePlugin(profile, manifest, hash) && pluginApproved(profile, manifest, hash) &&
        !pluginApproved(profile, renamed, hash), "quick: a changed label is asked again");
    auto before = manifest; // As approved by the version that declared none: the update asks again.
    before.quickActions.clear();
    require(approvePlugin(profile, before, hash) && pluginApproved(profile, before, hash) &&
        !pluginApproved(profile, manifest, hash), "quick: actions added by an update are asked");
    require(approvePlugin(profile, manifest, hash), "quick: approved");

    auto limits = quick();
    limits.idleMs = 2000;
    const PluginGate gate;
    PluginManager manager(plugins, [] {}, limits, {}, profile);
    const auto state = [&] {
        const auto all = manager.status();
        return all.empty() ? PluginState::failed : all.front().state;
    };
    const auto action = [&](std::wstring_view id) {
        for (const auto& each : manager.quickActions()) if (each.id == id) return each;
        return PluginQuickAction{};
    };
    manager.setEnabled({L"test.quick"});
    require(eventually([&] { return state() == PluginState::idle; }), "quick: waits without a process");
    const auto listed = manager.quickActions();
    require(manager.status().front().pid == 0 && listed.size() == 4 && listed[0].id == L"slow" &&
        listed[1].id == L"no" && listed[3].id == L"crash" && listed[0].pluginName == L"Quick" && listed[0].enabled,
        "quick: listed before it runs");
    manager.runQuickAction(L"test.quick", L"nothing");
    manager.runQuickAction(L"test.other", L"slow");
    require(state() == PluginState::idle, "quick: an unknown action starts nothing");

    const auto useSlow = [&](bool twice) {
        manager.runQuickAction(L"test.quick", L"slow");
        require(action(L"slow").state == PluginQuickActionState::running && action(L"slow").message.empty(),
            "quick: shown as running at once");
        bool received = false;
        if (eventually([&] {
            if (!received && gate.reached(0)) {
                // The first use has left the queue but is not answered yet. The next must be ignored.
                received = true;
                require(action(L"slow").state == PluginQuickActionState::running, "quick: still running");
                if (twice) manager.runQuickAction(L"test.quick", L"slow");
                gate.resume();
            }
            return received && action(L"slow").state == PluginQuickActionState::ready;
        })) return;
        // It failed once on CI without saying whether the action was late or had been refused.
        const auto now = action(L"slow");
        const auto plugin = manager.status().front();
        std::fprintf(stderr, "plugins: received %d, action %d \"%s\", plugin %d \"%s\" in \"%s\"\n",
            static_cast<int>(received), static_cast<int>(now.state),
            winrt::to_string(now.message).c_str(), static_cast<int>(plugin.state),
            winrt::to_string(plugin.error).c_str(), winrt::to_string(plugin.phase).c_str());
        require(false, twice ? "quick: done" : "quick: started again");
    };
    useSlow(true);
    require(action(L"slow").message == L"done 1" && state() == PluginState::running, "quick: the plugin says how");
    manager.runQuickAction(L"test.quick", L"no");
    require(eventually([&] { return action(L"no").state == PluginQuickActionState::failed; }) &&
        action(L"no").message == L"cannot now" && action(L"no").enabled, "quick: refused by the plugin");
    manager.runQuickAction(L"test.quick", L"fail");
    require(eventually([&] { return action(L"fail").state == PluginQuickActionState::failed; }) &&
        action(L"fail").message == L"実行できませんでした" && state() == PluginState::running,
        "quick: an error answer does not end the plugin");

    require(eventually([&] { return state() == PluginState::idle; }), "quick: ended when unused");
    require(manager.status().front().pid == 0 && action(L"slow").message == L"done 1", "quick: the outcome stays");
    useSlow(false);
    require(action(L"slow").message == L"done 1", "quick: started again");

    manager.runQuickAction(L"test.quick", L"crash");
    require(eventually([&] { return state() == PluginState::failed; }), "quick: a crash is shown");
    require(eventually([&] { return action(L"crash").state == PluginQuickActionState::failed; }) &&
        action(L"crash").message == L"停止しました" && !action(L"crash").enabled && !action(L"slow").enabled,
        "quick: nothing can be run after a crash");
    manager.runQuickAction(L"test.quick", L"slow");
    require(state() == PluginState::failed, "quick: a use does not restart a failed plugin");
    manager.restart(L"test.quick");
    require(eventually([&] { return state() == PluginState::idle; }) && action(L"crash").enabled &&
        action(L"crash").message.empty(), "quick: restarted");
    manager.stop(L"test.quick");
    require(eventually([&] { return state() == PluginState::failed; }) && !action(L"slow").enabled,
        "quick: stopped by the user");
    manager.restart(L"test.quick");
    require(eventually([&] { return state() == PluginState::idle; }), "quick: waiting again");
    // The program changes after it was listed: the press must not start it, nor stay running.
    std::ofstream(folder / "plugin.exe", std::ios::binary | std::ios::app) << 'x';
    manager.runQuickAction(L"test.quick", L"slow");
    require(eventually([&] { return state() == PluginState::failed; }) &&
        action(L"slow").state == PluginQuickActionState::failed && action(L"slow").message == L"停止しました",
        "quick: a changed program is not run");
    manager.setEnabled({});
    require(eventually([&] { return manager.quickActions().empty(); }), "quick: turned off");
}
void checkState(const fs::path& program,const fs::path& root) {
    const auto plugins=root/"plugins";
    const auto profile=profileDirectory(root,DataProfile::development);
    const auto product=profileDirectory(root,DataProfile::product);
    const auto prepare=[&](std::string id,std::string declaration){
        const auto folder=plugins/id;
        fs::create_directories(folder);
        fs::copy_file(program,folder/"plugin.exe",fs::copy_options::overwrite_existing);
        write(folder/"mode.txt","state");
        write(folder/"plugin.json",manifest(id,"plugin.exe",declaration));
        return loadPluginManifest(folder);
    };
    const std::string settings=R"(,"settings":{"schemaVersion":1,"fields":[
      {"key":"greeting","label":"Greeting","type":"string","default":"initial","maxLength":16},
      {"key":"on","label":"On","type":"boolean","default":true},
      {"key":"scale","label":"Scale","type":"number","default":1.25,"minimum":1,"maximum":2},
      {"key":"count","label":"Count","type":"integer","default":2,"minimum":1,"maximum":5},
      {"key":"mode","label":"Mode","type":"enum","default":"full","choices":["full","short"]}
    ]})";
    auto loaded=prepare("test.state.opted",R"(,"permissions":["events:theme"])"+settings);
    require(loaded.manifest&&loaded.manifest->settings,"state settings declaration");
    auto& plugin=*loaded.manifest;
    auto defaults=loadPluginValues(profile,plugin);
    require(defaults.values.size()==5&&std::get<std::wstring>(defaults.values[0])==L"initial","settings defaults");
    defaults.values[0]=std::wstring(L"saved");
    auto invalid=defaults.values;
    invalid[1]=std::wstring(L"true");
    require(!savePluginValues(profile,plugin,invalid),"settings type refused");
    invalid=defaults.values;
    invalid[3]=2.5;
    require(!savePluginValues(profile,plugin,invalid),"fraction refused for integer");
    require(savePluginValues(profile,plugin,defaults.values),"settings saved");
    require(loadPluginValues(profile,plugin).values==defaults.values&&
        loadPluginValues(product,plugin).values!=defaults.values,"settings profile isolation");
    auto revised=plugin;
    revised.settings->fields.pop_back();
    auto extra=revised.settings->fields.back();
    extra.key=L"new";
    revised.settings->fields.push_back(extra);
    require(loadPluginValues(profile,revised).values==std::vector<PluginValue>{
        std::wstring(L"saved"),true,1.25,2.0,2.0},"same-version added and removed keys");
    ++revised.settings->version;
    require(std::get<std::wstring>(loadPluginValues(profile,revised).values[0])==L"initial","new schema defaults");

    auto newer=defaults.values;
    newer[0]=std::wstring(L"new");
    require(savePluginValues(profile,plugin,newer),"settings backup generation");
    write(profile/"plugin-settings"/"test.state.opted.json","broken");
    const auto recovered=loadPluginValues(profile,plugin);
    require(recovered.recovered&&recovered.values==defaults.values,"settings recovered from backup");
    const auto blocked=root/"blocked";
    write(blocked,"file");
    require(!savePluginValues(blocked,plugin,newer)&&loadPluginValues(profile,plugin).values==defaults.values,
        "save failure does not apply values");
    write(root/"abc","abc");
    require(PluginEntryFile(root/"abc").sha256()==L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "program hash is SHA-256");
    require(PluginEntryFile(root/"absent").sha256().empty(),"an unreadable program has no hash");
    {
        const PluginEntryFile held(root/"abc");
        std::ofstream writer(root/"abc",std::ios::binary|std::ios::app);
        std::error_code renamed;
        fs::rename(root/"abc",root/"moved",renamed);
        require(!writer&&renamed,"the program cannot be swapped while it is being checked");
    }
    const auto hash=PluginEntryFile(plugin.entry).sha256();
    require(!pluginApproved(profile,plugin,hash)&&approvePlugin(profile,plugin,hash)&&pluginApproved(profile,plugin,hash)&&
        !pluginApproved(product,plugin,hash),"approval is explicit and profile-scoped");
    require(!pluginApproved(profile,plugin,std::wstring(64,L'0'))&&!pluginApproved(profile,plugin,L"")&&
        !approvePlugin(profile,plugin,L""),"another program is not approved");
    auto unapproved=plugin;
    unapproved.permissions.push_back(L"events:media");
    require(!pluginApproved(profile,unapproved,hash),"changed permissions require new approval");
    write(profile/"plugin-approvals"/"test.state.opted.json",
        R"({"version":1,"contributes":["topbar"],"permissions":["events:theme"],"settings":true})");
    require(!pluginApproved(profile,plugin,hash)&&approvePlugin(profile,plugin,hash),
        "an approval that does not name the program is asked again");
    require(!prepare("test.state.bad",R"(,"settings":{"schemaVersion":1,"fields":[{"key":"bad","label":"bad",
        "type":"integer","default":2.5}]})").manifest,"invalid settings definition rejected");
    const auto minimal=prepare("test.state.minimal","");
    require(minimal.manifest.has_value(),"legacy manifest");

    const auto shows=[&](PluginManager& manager,std::wstring_view id,std::wstring_view caption){
        for(const auto& status:manager.status())
            if(status.id==id)return status.items.size()==1&&status.items[0].text==caption;
        return false;
    };
    const auto approve=[&](const PluginManifest& manifest){
        return approvePlugin(profile,manifest,PluginEntryFile(manifest.entry).sha256());
    };
    PluginManager manager(plugins,[]{},quick(),{},profile);
    const auto refused=[&](std::wstring_view id){
        for(const auto& status:manager.status())
            if(status.id==id)return status.state==PluginState::failed&&status.code==PluginError::manifest&&
                status.hold==PluginHold::approval&&!status.pid;
        return false;
    };
    manager.setTheme({true,false,RGB(1,2,3)});
    manager.setEnabled({L"test.state.minimal"});
    require(eventually([&]{return refused(L"test.state.minimal");}),"a plugin without a recorded approval is not started");
    {
        PluginStatus unapprovedStatus;
        for(const auto& each:manager.status())if(each.id==L"test.state.minimal")unapprovedStatus=each;
        const auto msg=widgetStopMessage(false,unapprovedStatus.code,unapprovedStatus.hold,false,false,
            unapprovedStatus.error);
        const auto across=[](std::wstring_view text,int japanese,int other){
            int width=0;
            for(const wchar_t c:text)width+=c>=0x2000?japanese:other;
            return width;
        };
        for(const auto& [w,h]:{std::pair{120,80},std::pair{240,80}}){
            const int width=widgetPartsRoom(w,h).width;
            const int height=std::max(0,widgetPartsRoom(w,h).height-24);
            const auto notice=widgetNotice(L"Minimal",msg,width,height,
                [&](std::wstring_view text){return across(text,12,7);},
                [&](std::wstring_view text){return 21*((across(text,14,8)+width-1)/std::max(1,width));});
            require(notice.title.find(L"再承認が必要")!=std::wstring::npos&&
                notice.body.find(L"オフ")!=std::wstring::npos&&notice.body.find(L"オン")!=std::wstring::npos,
                "unapproved plugin re-approval notice fits on low heights");
        }
    }
    manager.setEnabled({});
    require(approve(*minimal.manifest),"minimal approved");
    manager.setEnabled({L"test.state.opted",L"test.state.minimal"});
    require(eventually([&]{return shows(manager,L"test.state.opted",L"saved light #010203")&&
        shows(manager,L"test.state.minimal",L"none none");}),"initial settings and permitted theme before first render");
    manager.setTheme({false,true,RGB(16,32,48)});
    require(eventually([&]{return shows(manager,L"test.state.opted",L"saved contrast #102030");}),"changed theme");
    require(savePluginValues(profile,plugin,newer),"update persisted");
    manager.settingsChanged(plugin.id);
    require(eventually([&]{return shows(manager,L"test.state.opted",L"new contrast #102030");}),"settings delivered after save");
    uint64_t generation=0;
    for(const auto& view:manager.status())if(view.id==plugin.id)generation=view.generation;
    manager.restart(plugin.id);
    require(eventually([&]{
        for(const auto& view:manager.status())if(view.id==plugin.id&&view.generation!=generation)
            return shows(manager,L"test.state.opted",L"new contrast #102030");
        return false;
    }),"state after target restart");

    // A changed program waits for a new approval; the plugin that did not change keeps running.
    manager.setEnabled({L"test.state.opted"});
    require(eventually([&]{ // The old process may still hold its program for a moment.
        std::ofstream changed(minimal.manifest->entry,std::ios::binary|std::ios::app);
        return static_cast<bool>(changed.put('\0').flush());
    }),"program changed");
    manager.setEnabled({L"test.state.opted",L"test.state.minimal"});
    require(eventually([&]{return refused(L"test.state.minimal");})&&shows(manager,L"test.state.opted",L"new contrast #102030"),
        "a changed program is not started");
    manager.setEnabled({L"test.state.opted"});
    require(approve(*minimal.manifest),"changed program approved");
    manager.setEnabled({L"test.state.opted",L"test.state.minimal"});
    require(eventually([&]{return shows(manager,L"test.state.minimal",L"none none");}),"approved program runs again");

    // Why one was not started is told apart where the code is the same or says too little.
    std::vector<std::wstring> absent;
    for(size_t i=0;i<=pluginMaxStandby;++i)absent.push_back(L"test.state.absent"+std::to_wstring(i));
    manager.setEnabled(absent);
    require(eventually([&]{
        const auto all=manager.status();
        return all.size()==absent.size()&&std::all_of(all.begin(),all.end()-1,[](const PluginStatus& status){
            return status.state==PluginState::failed&&status.hold==PluginHold::missing;
        })&&all.back().state==PluginState::failed&&all.back().hold==PluginHold::tooMany;
    }),"a plugin that is not there, and one too many");
}


// What an SDK plugin answers to these lines, and what its connected callback was told.
std::vector<luardex::Host> serve(const std::string& lines, std::vector<std::string>& answers,
    luardex::Plugin plugin = {}) {
    std::stringstream input(lines), output;
    std::vector<luardex::Host> seen;
    plugin.render = [](std::wstring_view) { return luardex::Items{}; };
    plugin.connected = [&](const luardex::Host& host) { seen.push_back(host); };
    const auto tied = std::cin.tie();
    auto* originalInput = std::cin.rdbuf(input.rdbuf());
    auto* originalOutput = std::cout.rdbuf(output.rdbuf());
    luardex::run(plugin);
    std::cin.rdbuf(originalInput);
    std::cout.rdbuf(originalOutput);
    std::cin.tie(tied);
    for (std::string line; std::getline(output, line);) answers.push_back(line);
    return seen;
}

void checkSearchCallbacks() {
    luardex::Plugin plugin;
    int legacy = 0;
    plugin.search = [&](std::wstring_view) { ++legacy; return luardex::Results{}; };
    plugin.activate = [&](std::wstring_view) { ++legacy; };
    std::vector<std::uint64_t> asked, cancelled, chosen;
    plugin.searchWithContext = [&](const luardex::SearchRequest& request) {
        require(request.query == L"abc" && request.limit == (asked.empty() ? 1u : 8u), "SDK query and limit");
        asked.push_back(request.generation);
        luardex::Results results;
        results.add(L"one", L"One").add(L"two", L"Two");
        return results;
    };
    plugin.activateWithContext = [&](std::wstring_view id, std::uint64_t generation) {
        require(id == L"one", "SDK result id");
        chosen.push_back(generation);
    };
    plugin.cancelSearch = [&](std::uint64_t generation) { cancelled.push_back(generation); };
    std::vector<std::string> answers;
    serve(R"({"jsonrpc":"2.0","method":"search.cancel","params":{"generation":3}}
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":0,"id":"a.b"}}
{"jsonrpc":"2.0","id":2,"method":"search","params":{"query":"abc","generation":4294967297,"limit":1}}
{"jsonrpc":"2.0","method":"search.activate","params":{"id":"one","generation":4294967297}}
{"jsonrpc":"2.0","method":"search.cancel","params":{"generation":4294967297}}
{"jsonrpc":"2.0","method":"search.cancel","params":{}}
{"jsonrpc":"2.0","method":"search.cancel","params":{"generation":-1}}
{"jsonrpc":"2.0","method":"search.activate","params":{"id":"one","generation":0.5}}
{"jsonrpc":"2.0","id":3,"method":"search","params":{"query":"abc","generation":9007199254740992}}
{"jsonrpc":"2.0","id":4,"method":"search","params":{"query":"abc","limit":0}}
{"jsonrpc":"2.0","id":5,"method":"search","params":{"query":"abc","limit":9}}
{"jsonrpc":"2.0","id":6,"method":"search","params":{"query":"abc","limit":1.5}}
{"jsonrpc":"2.0","id":7,"method":"search","params":{"query":"abc"}}
)", answers, plugin);
    require(legacy == 0 && asked == std::vector<std::uint64_t>{4294967297ULL, 0} &&
        chosen == std::vector<std::uint64_t>{4294967297ULL} && cancelled == chosen, "SDK search generations");
    require(answers.size() == 7, "only requests get replies");
    const auto first = parsePluginMessage(answers[1]), last = parsePluginMessage(answers.back());
    require(first && first->body.GetNamedArray(L"results").Size() == 1 &&
        first->body.GetNamedArray(L"results").GetObjectAt(0).GetNamedString(L"id") == L"one" &&
        last && last->body.GetNamedArray(L"results").Size() == 2, "SDK response obeys the requested limit");
    for (size_t i = 2; i < 6; ++i) {
        const auto error = parsePluginMessage(answers[i]);
        require(error && error->kind == PluginMessage::Kind::failure && error->body.GetNamedNumber(L"code") == -32602,
            "invalid search parameters");
    }
}

void checkCrossVersionCompat(const fs::path& testPlugin, const fs::path& frozenFolder, const fs::path& folder) {
    const auto alpha8Host = PluginHostInfo{hostVersion(0, 1, 0, 8), {L"topbar", L"theme", L"settings", L"panel", L"native-ui",
        L"widget", L"search", L"media-events", L"window-events", L"quick-actions", L"power-events", L"display-events",
        L"network-events", L"app-events"}};
    const auto currentHost = luardexPluginHost();

    // Direction 1: current SDK plugin adapting to pre-negotiation, alpha.8, and pre-#466 hosts over wire.
    const auto runSdkAgainstHost = [&](const std::string& lines, bool expectGrid, bool expectRowHeight,
                                       const std::wstring& expectText, const char* what) {
        bool hasGrid = false, hasRowHeight = false, hasSliderValue = false, hasStyle = false;
        luardex::Plugin plugin;
        plugin.connected = [&](const luardex::Host& host) {
            hasGrid = host.has(L"view-grid");
            hasRowHeight = host.has(L"view-row-height");
            hasSliderValue = host.has(L"view-slider-value");
            hasStyle = host.has(L"widget-style");
        };
        plugin.widget = [&](std::wstring_view, const JsonObject&) {
            luardex::View view;
            const auto room = luardex::widgetSize().value_or(luardex::Size{212, 92});
            const auto style = luardex::widgetStyle();
            view.text(std::to_wstring(room.width) + L"x" + std::to_wstring(room.height) +
                (style.empty() ? L"" : L":" + style));
            view.slider(L"s", L"L", 1, 0, 10, 1, false, !hasSliderValue);
            if (hasGrid) view.grid(2, {{L"1"}, {L"2"}}, hasRowHeight ? 36 : 0);
            return view;
        };
        std::stringstream input(lines), output;
        const auto tied = std::cin.tie();
        auto* originalInput = std::cin.rdbuf(input.rdbuf());
        auto* originalOutput = std::cout.rdbuf(output.rdbuf());
        const int exit = luardex::run(plugin);
        std::cin.rdbuf(originalInput);
        std::cout.rdbuf(originalOutput);
        std::cin.tie(tied);
        require(exit == 0, std::string("compat wire run: ") + what);
        std::vector<std::string> answers;
        for (std::string line; std::getline(output, line);) answers.push_back(line);
        require(answers.size() == 2, std::string("compat wire reply count: ") + what);
        const auto rendered = parsePluginMessage(answers[1]);
        require(rendered && rendered->kind == PluginMessage::Kind::response, std::string("compat wire reply: ") + what);
        std::wstring error;
        const auto view = parsePluginView(rendered->body, error);
        require(view.has_value(), std::string("compat wire view: ") + what + ": " + winrt::to_string(error));
        require(view->children[0].text == expectText, std::string("compat wire text: ") + what);
        require(view->children[1].type == ViewType::slider && view->children[1].valueShown,
            std::string("compat wire slider showValue: ") + what);
        require((view->children.size() == 3) == expectGrid, std::string("compat wire grid presence: ") + what);
        if (expectGrid)
            require(view->children[2].type == ViewType::grid &&
                (view->children[2].value > 0) == expectRowHeight, std::string("compat wire rowHeight: ") + what);
    };
    runSdkAgainstHost(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":0,"id":"test.compat"}})" "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"render","params":{"target":"widget","widget":"board"}})" "\n",
        false, false, L"212x92", "pre-negotiation host");
    runSdkAgainstHost(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":0,"id":"test.compat","hostVersion":"0.1.0.8","features":["topbar","theme","settings","panel","native-ui","widget","search","media-events","window-events","quick-actions","power-events","display-events","network-events","app-events"]}})" "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"render","params":{"target":"widget","widget":"board"}})" "\n",
        false, false, L"212x92", "alpha.8 host");
    runSdkAgainstHost(
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":0,"id":"test.compat","hostVersion":"0.1.0.8","features":["topbar","theme","settings","panel","native-ui","widget","search","media-events","window-events","quick-actions","power-events","display-events","network-events","app-events","view-image","view-field","view-grid","view-chart","widget-size","events-weather","data-folder"]}})" "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"render","params":{"target":"widget","widget":"board","size":{"width":452,"height":452}}})" "\n",
        true, false, L"452x452", "pre-#466 host");

    const auto makePlugin = [&](const fs::path& program, const std::string& name, const std::string& mode,
                                const std::string& id, const std::string& extra,
                                const std::string& contributes = "[\"topbar\",\"panel\",\"widget\"]") {
        const auto target = folder / name;
        fs::create_directories(target);
        fs::copy_file(program, target / "plugin.exe", fs::copy_options::overwrite_existing);
        if (!mode.empty()) write(target / "mode.txt", mode);
        auto text = manifest(id, "plugin.exe", extra);
        text.replace(text.find("[\"topbar\"]"), 10, contributes);
        write(target / "plugin.json", text);
        const auto loaded = loadPluginManifest(target);
        require(loaded.manifest.has_value(), "compat manifest: " + name);
        return *loaded.manifest;
    };

    // Direction 1: subprocess PluginProcess with sizes & styles under alpha.8 (no widget-size / widget-style).
    const auto styled = makePlugin(testPlugin, "styled-parts", "parts", "test.compat.parts",
        R"(,"widgets":[{"id":"board","name":"Board",)"
        R"("sizes":[{"name":"Small","width":160,"height":80},{"name":"Large","width":480,"height":480}],)"
        R"("styles":[{"id":"plain","name":"Plain"},{"id":"bold","name":"Bold"}]}])");
    {
        PluginProcess process(styled, quick(), {}, alpha8Host);
        require(process.start(), "compat styled start");
        const auto view = process.renderWidget(L"board", {}, widgetPartsRoom(480, 480), L"bold");
        require(view && view->children.at(1).text == L"no size", "compat styled room/style negotiation");
    }

    // Direction 2: legacy manifests without "widgets" checked without spawning extra processes.
    {
        std::string topbarAndWidget = manifest("test.compat.frozenw", "plugin.exe");
        topbarAndWidget.replace(topbarAndWidget.find("[\"topbar\"]"), 10, "[\"topbar\",\"widget\"]");
        const auto both = parsePluginManifest(topbarAndWidget, frozenFolder);
        require(both.manifest && pluginRunnable(*both.manifest, currentHost),
            "sdk-v0 legacy topbar+widget manifest still runnable");
        std::string widgetOnly = manifest("test.compat.frozeno", "plugin.exe");
        widgetOnly.replace(widgetOnly.find("[\"topbar\"]"), 10, "[\"widget\"]");
        const auto only = parsePluginManifest(widgetOnly, frozenFolder);
        require(only.manifest && !pluginRunnable(*only.manifest, currentHost),
            "sdk-v0 legacy widget-only manifest without widgets array is not runnable");
    }

    // Direction 2: legacy minimal widget plugin (no sizes, styles, requires, minHostVersion) on current host.
    const auto legacyManifest = makePlugin(testPlugin, "legacy-counter", "widgets", "test.compat.legacy",
        R"(,"widgets":[{"id":"counter","name":"Counter"}])", "[\"widget\"]");
    {
        PluginProcess process(legacyManifest, quick(), {}, currentHost);
        require(process.start() && process.sendWidgetState(L"counter", true), "legacy widget start");
        for (const auto& [w, h] : {std::pair{120, 48}, std::pair{240, 120}, std::pair{280, 240}, std::pair{480, 480}}) {
            const auto view = process.renderWidget(L"counter", {}, widgetPartsRoom(w, h), L"simple");
            require(view && view->children.size() >= 4 && view->children[3].type == ViewType::slider &&
                view->children[3].valueShown, "legacy widget render on current host");
        }
        require(process.sendWidgetInput(L"counter", {L"add"}), "legacy widget input");
        const auto updated = process.renderWidget(L"counter", {}, widgetPartsRoom(240, 120));
        require(updated && updated->children.at(1).text == L"1", "legacy widget count updated");
    }
}

void checkNegotiation(const fs::path& testPlugin, const fs::path& frozen, const fs::path& hello,
    const fs::path& appResource, const fs::path& fixtures, const fs::path& folder) {
    checkSearchCallbacks();
    fs::create_directories(folder);
    write(folder / "plugin.exe", "x");
    const auto parsed = [&](const std::string& extra) {
        return parsePluginManifest(manifest("test.plugin.one", "plugin.exe", extra), folder);
    };
    for (const auto* extra : {",\"minHostVersion\":\"1\"", ",\"minHostVersion\":\"0.1\"",
             ",\"minHostVersion\":\"0.1.0.6.1\"", ",\"minHostVersion\":\"0.1.x\"", ",\"minHostVersion\":6",
             ",\"requires\":\"panel\"", ",\"requires\":[\"Panel\"]", ",\"requires\":[\"panel\",\"panel\"]",
             ",\"requires\":[1]", ",\"requires\":[\"\"]"})
        require(!parsed(extra).manifest, std::string("accepted: ") + extra);
    require(parsed(",\"future\":{\"a\":1}").manifest.has_value(), "a manifest key this build does not know is skipped");
    const auto unknown = parsePluginManifest(
        "{\"manifestVersion\":1,\"apiVersion\":0,\"name\":\"T\",\"version\":\"1.0.0\",\"id\":\"test.plugin.one\","
        "\"entry\":\"plugin.exe\",\"contributes\":[\"hologram\"]}", folder);
    require(!unknown.manifest && describePluginReason(unknown.error).starts_with(L"新しい版の Luardex が必要な可能性があります（"),
        "a value of a newer version is not the author's mistake");
    require(!unknown.manifest && unknown.error.find(L"newer Luardex") != std::wstring::npos,
        "a value this build does not know says so");

    const PluginHostInfo host{hostVersion(0, 1, 0, 6), {L"topbar", L"theme"}};
    const auto unmet = [&](const std::string& extra) {
        const auto result = parsed(extra);
        require(result.manifest.has_value(), "negotiation manifest");
        return pluginUnmetRequirement(*result.manifest, host);
    };
    for (const auto* extra : {"", ",\"minHostVersion\":\"0.1.0\"", ",\"minHostVersion\":\"0.1.0.6\"",
             ",\"minHostVersion\":\"0.0.9.9\"", ",\"requires\":[\"topbar\",\"theme\"]", ",\"requires\":[]"})
        require(unmet(extra).empty(), std::string("refused: ") + extra);
    require(unmet(",\"minHostVersion\":\"0.1.0.7\"").find(hostVersion(0, 1, 0, 7)) != std::wstring::npos &&
        !unmet(",\"minHostVersion\":\"0.2.0\"").empty() && !unmet(",\"minHostVersion\":\"0.1.0.10\"").empty(),
        "a newer host version is asked for by number");
    require(unmet(",\"requires\":[\"theme\",\"panel\",\"search\"]").find(L"panel、search") != std::wstring::npos,
        "missing features are named");

    // The version plugins are told is the one in the program's own version resource. Both follow
    // cmake/LuardexVersion.cmake through these macros.
    std::ifstream resource(appResource);
    std::string rc((std::istreambuf_iterator<char>(resource)), std::istreambuf_iterator<char>());
    require(rc.find("FILEVERSION LUARDEX_VERSION_MAJOR,LUARDEX_VERSION_MINOR,LUARDEX_VERSION_PATCH,"
        "LUARDEX_VERSION_BUILD") != std::string::npos, "app.rc takes its version from the build");
    const std::string numbers = std::to_string(LUARDEX_VERSION_MAJOR) + "." + std::to_string(LUARDEX_VERSION_MINOR) +
        "." + std::to_string(LUARDEX_VERSION_PATCH) + "." + std::to_string(LUARDEX_VERSION_BUILD);
    require(pluginUtf8(luardexPluginHost().version) == numbers, "the plugin host version matches the build");

    const auto make = [&](const fs::path& program, const std::string& name, const std::string& mode,
                          const std::string& extra, const std::string& id = "test.plugin.one") {
        const auto target = folder / name;
        fs::create_directories(target);
        fs::copy_file(program, target / "plugin.exe", fs::copy_options::overwrite_existing);
        if (!mode.empty()) write(target / "mode.txt", mode);
        write(target / "plugin.json", manifest(id, "plugin.exe", extra));
        const auto loaded = loadPluginManifest(target);
        require(loaded.manifest.has_value(), "negotiation fixture");
        return *loaded.manifest;
    };
    {
        PluginProcess process(make(testPlugin, "host", "host", ""), quick(), {}, host);
        require(process.start(), "host fixture start");
        const auto items = process.render(L"topbar");
        require(items && items->size() == 1 && (*items)[0].text == L"0.1.0.6 topbar theme",
            "initialize tells the plugin the host version and features");
    }
    {
        PluginProcess process(make(testPlugin, "unmet", "ok", ",\"requires\":[\"panel\"]"), quick(), {}, host);
        require(!process.start() && process.errorCode() == PluginError::unsupported && !process.processId(),
            "a plugin whose requirements are not met is not started");
    }
    {
        PluginProcess process(make(frozen, "frozen", "", ""), quick(), {}, luardexPluginHost(), folder / "frozen-data");
        require(process.start() && process.sdkVersion().empty(), "a plugin built with the old SDK starts");
        auto items = process.render(L"topbar");
        require(items && (*items)[0].text == L"Frozen" && process.sendAction(L"greet"), "old SDK render and action");
        require(eventually([&] { return process.takeInvalidated(); }), "old SDK invalidate");
        items = process.render(L"topbar");
        require(items && (*items)[0].text == L"Changed" && process.error().empty(), "old SDK render after action");
        require(!process.renderWidget(L"counter") && process.running() && process.error().empty(),
            "old SDK ignores undeclared renderWidget");
    }
    {
        PluginProcess process(make(hello, "current", "", ""), quick());
        require(process.start() && process.sdkVersion() == luardex::sdkVersion, "the current SDK names its version");
        const auto host = luardexPluginHost();
        require(host.features ==
            std::vector<std::wstring>{L"topbar", L"theme", L"settings", L"panel", L"native-ui", L"widget", L"search",
                L"media-events", L"window-events", L"quick-actions",
                L"power-events", L"display-events", L"network-events", L"app-events",
                L"view-image", L"view-field", L"view-grid", L"view-chart", L"widget-size", L"events-weather",
                L"data-folder", L"view-slider-value", L"view-row-height", L"widget-style", L"topbar-button-glyph"},
            "what this app offers");
        // A plugin can refuse to run where a part is missing, instead of having its view refused there.
        const auto needs = make(hello, "needs-field", "", ",\"requires\":[\"view-field\",\"widget-size\"]");
        PluginHostInfo before = host;
        std::erase(before.features, L"view-field");
        require(pluginUnmetRequirement(needs, host).empty() && !pluginUnmetRequirement(needs, before).empty(),
            "a part of a view can be required");
    }
    {
        std::vector<std::string> answers;
        const auto seen = serve(
            R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"apiVersion":0,"id":"a.b"}})" "\n", answers);
        require(seen.size() == 1 && seen[0].version.empty() && seen[0].features.empty() && !seen[0].has(L"topbar") &&
            answers.size() == 1, "a host from before negotiation");
        answers.clear();
        // The fixture is the shape of this negotiation on the wire: a request and the answer to it.
        std::ifstream fixture(fixtures / "negotiation.jsonl");
        std::string request, expected;
        require(std::getline(fixture, request) && std::getline(fixture, expected), "negotiation fixture lines");
        const auto told = serve(request + "\n", answers);
        require(told.size() == 1 && told[0].version == hostVersion(0, 1, 0, 6) && told[0].has(L"topbar") &&
            told[0].has(L"settings") && !told[0].has(L"panel") && told[0].features.size() == 3 && answers.size() == 1,
            "the SDK passes the host to the plugin");
        const auto reply = parsePluginMessage(answers[0]), recorded = parsePluginMessage(expected);
        require(reply && recorded && reply->body.GetNamedString(L"sdkVersion") == luardex::sdkVersion &&
            !recorded->body.GetNamedString(L"sdkVersion", L"").empty() &&
            reply->body.GetNamedNumber(L"apiVersion") == recorded->body.GetNamedNumber(L"apiVersion"),
            "the answer matches the recorded one");
    }
    {
        const auto root = folder / "managed";
        fs::create_directories(root);
        const auto add = [&](const std::string& name, const std::string& extra, const std::string& id) {
            fs::create_directories(root / name);
            fs::copy_file(testPlugin, root / name / "plugin.exe", fs::copy_options::overwrite_existing);
            write(root / name / "mode.txt", "ok");
            write(root / name / "plugin.json", manifest(id, "plugin.exe", extra));
        };
        add("plain", "", "test.manager.plain");
        add("newer", ",\"minHostVersion\":\"9.0.0\"", "test.manager.newer");
        PluginManager manager(root, [] {}, quick(), {}, {}, host);
        manager.setEnabled({L"test.manager.plain", L"test.manager.newer"});
        require(eventually([&] {
            const auto status = manager.status();
            return status.size() == 2 && status[0].state == PluginState::running &&
                status[1].state == PluginState::failed && status[1].code == PluginError::unsupported &&
                !status[1].pid && status[1].error.find(L"9.0.0") != std::wstring::npos;
        }), "the manager runs what it can and explains what it cannot");
    }
    checkCrossVersionCompat(testPlugin, folder / "frozen", folder / "cross-compat");
}

int wmain(int argc, wchar_t** argv) {
    require(argc == 8, "expected: test-plugin hello counter samples-folder scratch-folder wire-fixture-folder frozen-plugin");
    winrt::init_apartment();
    const fs::path scratch{argv[5]};
    std::error_code error;
    fs::remove_all(scratch, error);
    fs::create_directories(scratch);
    checkManifests(scratch / L"manifests");
    checkProtocol();
    checkWireFixtures(argv[6]);
    checkSdkTranscript(argv[6]);
    checkViewPartsFixture(argv[6]);
    const Fixture fixture{argv[1], scratch / L"modes"};
    checkWellBehaved(fixture);
    checkFailures(fixture);
    checkSamples(argv[4], scratch / L"samples", argv[2], argv[3]);
    checkManager(argv[1], scratch / L"manager");
    checkLogBudget();
    checkManagerLog(argv[1], scratch / L"manager-log");
    checkPanels(argv[1], scratch / L"panels");
    checkWidgets(argv[1], scratch / L"widgets");
    checkParts(argv[1], scratch / L"parts");
    checkSearch(argv[1], scratch / L"search");
    checkIndependent(argv[1], scratch / L"independence");
    checkState(argv[1], scratch / L"state");
    checkWeather();
    checkEvents(argv[1], scratch / L"events");
    checkQueuedStops(argv[1], scratch / L"queued-stops");
    checkStops(argv[1], scratch / L"stops");
    checkQuickActions(argv[1], scratch / L"quick");
    checkNegotiation(argv[1], argv[7], argv[2], fs::path(argv[4]) / "../../src/resources/app.rc", argv[6],
        scratch / L"negotiation");
    return 0;
}
