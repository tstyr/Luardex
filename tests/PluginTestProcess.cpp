// A plugin that misbehaves on request: the first line of mode.txt in its folder says how.
#include "luardex_view.h" // First, as an author might: the header has to stand on its own.
#include "luardex_plugin.h"

#include <fstream>
#include <chrono>
#include <cstdio>
#include <thread>

namespace {
void respond(const luardex::JsonObject& request, const luardex::JsonObject& result) {
    luardex::JsonObject reply;
    reply.SetNamedValue(L"id", request.GetNamedValue(L"id"));
    reply.SetNamedValue(L"result", result);
    luardex::write(reply);
}
void raw(const luardex::JsonObject& request, const std::string& result) {
    const int id = static_cast<int>(request.GetNamedNumber(L"id"));
    std::cout << "{\"jsonrpc\":\"2.0\",\"id\":" << id << ",\"result\":" << result << "}\n" << std::flush;
}
// Gives the host a copy of this process's output pipe, which ending the job does not close.
void leakOutput() {
    wchar_t value[32]{};
    GetEnvironmentVariableW(L"LUARDEX_TEST_HOST_PID", value, 32);
    const HANDLE host = OpenProcess(PROCESS_DUP_HANDLE, FALSE, std::wcstoul(value, nullptr, 10));
    HANDLE copy{};
    if (host && DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_OUTPUT_HANDLE), host, &copy, 0, FALSE,
            DUPLICATE_SAME_ACCESS))
        luardex::log(std::to_wstring(reinterpret_cast<uintptr_t>(copy)));
    if (host) CloseHandle(host);
}
void gate() {
    wchar_t name[128]{};
    GetEnvironmentVariableW(L"LUARDEX_TEST_REACHED", name, 128);
    const HANDLE reached = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    GetEnvironmentVariableW(L"LUARDEX_TEST_RELEASE", name, 128);
    const HANDLE release = OpenEventW(SYNCHRONIZE, FALSE, name);
    if (!reached || !release || !SetEvent(reached) || WaitForSingleObject(release, 15000) != WAIT_OBJECT_0)
        std::exit(7);
    CloseHandle(reached);
    CloseHandle(release);
}
// A plugin with a panel, written with the SDK as an author would write one. It logs what it was asked.
int servePanel(const std::string& mode) {
    using namespace luardex;
    bool sync = false;
    double level = 0;
    std::wstring chosen = L"a";
    int renders = 0;
    Plugin plugin;
    plugin.render = [](std::wstring_view) {
        Items items;
        items.panelButton(L"open", L"Open", L"main").button(L"poke", L"Poke");
        return items;
    };
    plugin.action = [](std::wstring_view) { invalidate(); };
    plugin.panelState = [](std::wstring_view panel, bool open) {
        log((open ? L"opened " : L"closed ") + std::wstring(panel));
    };
    plugin.input = [&](const Input& input) {
        if (input.on) sync = *input.on;
        if (input.number) level = *input.number;
        if (!input.item.empty()) chosen = input.item;
        log(L"input " + input.id + (input.number ? L" " + std::to_wstring(std::lround(*input.number)) : L""));
        invalidate();
    };
    plugin.panel = [&](std::wstring_view panel) {
        log(L"panel-render " + std::wstring(panel));
        View view;
        if (mode == "panel-huge") { // Within the view limits, but more than one message may hold.
            const std::wstring wide(128, L'\x3042');
            std::vector<std::wstring> ids;
            for (int i = 0; i < 100; ++i) ids.push_back(L"r" + std::to_wstring(i));
            for (int half = 0; half < 2; ++half) {
                std::vector<Row> rows;
                for (int i = 0; i < 50; ++i) rows.push_back({ids[half * 50 + i], wide, wide});
                view.list(half ? L"more" : L"rows", L"Rows", rows);
            }
            return view;
        }
        view.text(std::to_wstring(++renders))
            .toggle(L"sync", L"Sync", sync)
            .slider(L"level", L"Level", level, 0, 100, 1)
            .button(L"go", L"Go")
            .button(L"off", L"Off", 0, true)
            .list(L"rows", L"Rows", {{L"a", L"A"}, {L"b", L"B"}}, chosen);
        if (mode == "panel-tall") { // Taller than the panel may be, so that it scrolls.
            std::vector<std::wstring> ids;
            for (int i = 0; i < 16; ++i) ids.push_back(L"t" + std::to_wstring(i));
            for (int i = 0; i < 16; ++i) view.button(ids[i], L"Extra " + std::to_wstring(i));
        }
        if (mode == "panel-slow") Sleep(400); // Within requestMs, long enough to see the panel loading.
        return view;
    };
    return run(plugin);
}

// Widgets, again written with the SDK. "counter" has a setting; "clock" only counts how often it was drawn.
int serveWidgets(const std::string& mode) {
    using namespace luardex;
    int presses = 0, renders = 0;
    double level = 0;
    Plugin plugin;
    plugin.render = [](std::wstring_view) {
        Items items;
        items.button(L"poke", L"Poke");
        return items;
    };
    plugin.action = [](std::wstring_view) { invalidate(); };
    plugin.widgetState = [](std::wstring_view widget, bool shown) {
        log((shown ? L"shown " : L"hidden ") + std::wstring(widget));
    };
    plugin.input = [&](const Input& input) {
        if (input.number) level = *input.number;
        else ++presses;
        log(L"input " + input.widget + L" " + input.id);
        invalidate();
    };
    plugin.widget = [&](std::wstring_view widget, const JsonObject& settings) {
        log(L"widget-render " + std::wstring(widget));
        if (widget == L"counter") {
            if (mode == "widgets-crash") std::exit(3);
            if (mode == "widgets-hang") Sleep(10000);
        }
        std::wstring label = L"none";
        if (settings.HasKey(L"values")) label = settings.GetNamedObject(L"values").GetNamedString(L"label", L"none");
        View view;
        view.text(label).text(std::to_wstring(presses));
        if (widget == L"counter")
            view.button(L"add", L"Add").slider(L"level", L"Level", level, 0, 100, 1);
        else view.text(mode == "widgets-busy" || mode == "widgets-art" ? std::to_wstring(++renders) : L"clock");
        if (mode == "widgets-art") view.image(L"media.artwork", 64, L"Art"); // What the host draws of the track.
        // Asks again as fast as it is drawn.
        if (mode == "widgets-busy" || mode == "widgets-art") invalidate();
        return view;
    };
    return run(plugin);
}

// Fields and the room of a widget. The panel "main" and the widget "board" show the same: what was entered last, the
// room and two fields, one of them live.
int serveParts() {
    using namespace luardex;
    std::wstring entered = L"nothing";
    Plugin plugin;
    plugin.render = [](std::wstring_view) {
        Items items;
        items.panelButton(L"open", L"Open", L"main");
        return items;
    };
    plugin.input = [&](const Input& input) {
        entered = input.id + (input.committed ? L" done " : L" typed ") + (input.text ? L"[" + *input.text + L"]" : L"none");
        log(entered);
        invalidate();
    };
    plugin.panelState = [](std::wstring_view panel, bool open) {
        log((open ? L"opened " : L"closed ") + std::wstring(panel));
    };
    const auto view = [&] {
        const auto room = widgetSize();
        View view;
        view.text(entered.substr(0, wire::textUnits)) // The longest entry and what is said of it do not fit.
            .text((room ? std::to_wstring(room->width) + L" x " + std::to_wstring(room->height) : L"no size") +
                (widgetStyle().empty() ? L"" : L" " + widgetStyle()))
            .field(L"entry", L"Entry", {}, L"Type here", true).field(L"note", L"Note").field(L"shut", L"Shut", {}, {}, true, true);
        return view;
    };
    plugin.panel = [&](std::wstring_view) { return view(); };
    plugin.widget = [&](std::wstring_view, const JsonObject&) { return view(); };
    return run(plugin);
}

// Offers one candidate that repeats the query length; the query itself is never logged.
int serveSearch(const std::string& mode) {
    using namespace luardex;
    Plugin plugin;
    int asked = 0; // How often it was, which "search-widget" shows in its widget and in the top bar.
    plugin.render = [&](std::wstring_view) {
        if (mode == "search-drawing") {
            std::ofstream("drawing.txt") << 1; // Says that it is being drawn, before the host has the drawing.
            Sleep(500); // Well within requestMs.
        }
        Items items;
        items.button(L"poke", L"Poke");
        if (mode == "search-widget") items.text(L"asked " + std::to_wstring(asked));
        return items;
    };
    plugin.action = [](std::wstring_view) { log(L"poked"); };
    plugin.widget = [&](std::wstring_view, const JsonObject&) {
        View view;
        view.text(L"asked " + std::to_wstring(asked));
        return view;
    };
    plugin.search = [&](std::wstring_view query) {
        if (mode == "search-widget") {
            ++asked;
            invalidate(); // Before the answer, as one that shows what it was given does.
        }
        if (mode == "search-slow" && query == L"slow") Sleep(2200); // Longer than requestMs.
        if (mode == "search" && query == L"deadline") Sleep(620);
        if (mode == "search-late") Sleep(300); // In time, but after the built-in results are shown.
        if (mode == "search-told" || mode == "search-drawing")
            log(L"asked " + std::to_wstring(query.size())); // Only how long it was.
        if (mode == "search-crash") std::exit(3);
        if (mode == "search-error") throw std::runtime_error("no");
        Results results;
        results.add(L"length", std::to_wstring(query.size()), L"characters", L"Test", 0xE721);
        results.add(L"second", L"Second");
        return results;
    };
    plugin.activate = [](std::wstring_view id) { log(L"chosen " + std::wstring(id)); };
    return run(plugin);
}

DWORD startSleeper() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\" --sleep";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(exe, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child))
        return 0;
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return child.dwProcessId;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--sleep") {
        Sleep(60000);
        return 0;
    }
    std::string mode;
    std::getline(std::ifstream("mode.txt"), mode);
    if (mode == "crash") return 3;
    // These three misbehave when the panel is drawn; the loop below serves them.
    const bool brokenPanel = mode == "panel-bad" || mode == "panel-hang" || mode == "panel-crash";
    if (mode.starts_with("panel") && !brokenPanel) return servePanel(mode);
    if (mode.starts_with("widgets")) return serveWidgets(mode);
    if (mode == "parts") return serveParts();
    if (mode.starts_with("search") && mode != "search-bad") return serveSearch(mode);
    winrt::init_apartment();
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    std::string line;
    std::jthread updates;
    std::vector<std::jthread> spinning;
    int renders = 0;
    int presses = 0;
    std::wstring greeting=L"none", theme=L"none";
    std::wstring host=L"none";
    bool rendered=false;
    bool initialReceived=false;
    bool held=false;
    while (std::getline(std::cin, line)) {
        luardex::JsonObject message{nullptr};
        if (!luardex::JsonObject::TryParse(winrt::to_hstring(line), message)) continue;
        const std::wstring method{message.GetNamedString(L"method", L"")};
        if (method == L"initialize") {
            if (mode == "gated-init") gate();
            if (mode == "init-error") {
                std::cout << "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{}}\n" << std::flush;
                continue;
            }
            if (mode == "init-type") {
                raw(message, "{\"apiVersion\":\"0\"}");
                continue;
            }
            if (mode == "leak-output") leakOutput();
            if (mode == "host") {
                const auto params = message.GetNamedObject(L"params");
                host = params.GetNamedString(L"hostVersion", L"missing");
                for (const auto& value : params.GetNamedArray(L"features", luardex::JsonArray{}))
                    host += L" " + std::wstring(value.GetString());
            }
            luardex::JsonObject result;
            result.SetNamedValue(L"apiVersion", luardex::JsonValue::CreateNumberValue(mode == "wrong-api" ? 99 : 0));
            if (mode == "closed-input" && std::fclose(stdin) != 0) return 6;
            respond(message, result);
            if (mode == "closed-input") {
                Sleep(60000); // Its output stays open, but nothing the host sends can reach it now.
                return 0;
            }
            // A runaway plugin: every processor it may have, until it is ended.
            if (mode == "spin")
                for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
                    spinning.emplace_back([](std::stop_token stop) { while (!stop.stop_requested()) YieldProcessor(); });
            // Asks to be redrawn far more often than anything is drawn.
            if (mode == "storm") {
                updates = std::jthread([](std::stop_token stop) {
                    winrt::init_apartment();
                    while (!stop.stop_requested()) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                        if (!stop.stop_requested()) { luardex::invalidate(); luardex::invalidate(); }
                    }
                    winrt::uninit_apartment();
                });
            }
            if (mode == "updating") {
                updates = std::jthread([](std::stop_token stop) {
                    winrt::init_apartment();
                    while (!stop.stop_requested()) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(300));
                        if (!stop.stop_requested()) luardex::invalidate();
                    }
                    winrt::uninit_apartment();
                });
            }
            if (mode == "deaf") Sleep(60000);
            // Exits while a child of its keeps the output pipe open, so the host sees no end of output.
            if (mode == "orphan") return startSleeper() ? 0 : 5;
        } else if (mode == "search-bad" && method == L"search") {
            raw(message, R"({"results":[{"id":"Not An Id","title":"x"}]})");
        } else if (method == L"render") {
            if (brokenPanel && message.GetNamedObject(L"params").GetNamedString(L"target") == L"panel") {
                if (mode == "panel-crash") return 4;
                if (mode == "panel-hang") Sleep(60000);
                raw(message, R"({"view":{"type":"frame"}})");
                continue;
            }
            if (mode == "gated-render") gate();
            if (mode == "storm") luardex::log(L"render");
            if (mode == "render-error") {
                std::cout << R"({"jsonrpc":"2.0","id":2,"error":{"code":-32001,"message":"fixture"}})" << '\n' << std::flush;
                continue;
            }
            if (mode == "huge-number") {
                raw(message, "{\"items\":[{\"type\":\"number\",\"value\":1e999}]}");
                continue;
            }
            if (mode == "deep") {
                raw(message, "{\"items\":[],\"x\":" + std::string(32000, '[') + std::string(32000, ']') + "}");
                continue;
            }
            if (mode == "chatty") {
                // Never answers, but keeps the host busy with requests that are slow to read.
                const std::string request = "{\"jsonrpc\":\"2.0\",\"id\":900,\"method\":\"x\",\"params\":{\"pad\":\"" +
                    std::string(20000, 'a') + "\"}}\n";
                for (int i = 0; i < 32; ++i) std::cout << request;
                std::cout << std::flush;
                while (std::getline(std::cin, line)) std::cout << request << std::flush;
                return 0;
            }
            if (mode == "exit-mid") return 4;
            if (mode == "hang") Sleep(60000);
            if (mode == "bad-id") {
                std::cout << R"({"jsonrpc":"2.0","id":999,"result":{}})" << '\n' << std::flush;
                continue;
            }
            if (mode == "garbage") std::cout << "not a message\n" << std::flush;
            if (mode == "long-line") std::cout << std::string(100000, 'a') << std::flush;
            if (mode == "asks") {
                luardex::JsonObject request;
                request.SetNamedValue(L"id", luardex::JsonValue::CreateNumberValue(900));
                request.SetNamedValue(L"method", luardex::JsonValue::CreateStringValue(L"host.readFile"));
                luardex::write(request);
            }
            if (mode == "child") luardex::log(std::to_wstring(startSleeper()));
            if (mode == "logs") luardex::log(L"drawn\r\nsecond\tline");
            luardex::Items items;
            if (mode == "state") {
                if (!rendered) initialReceived=greeting!=L"none"&&theme!=L"none";
                rendered=true;
                if (!initialReceived&&greeting!=L"none") items.text(L"late initial state");
                else items.text(greeting+L" "+theme);
                luardex::JsonObject result;
                result.SetNamedValue(L"items",items.list());
                respond(message,result);
                continue;
            }
            if (mode == "bad-items") {
                raw(message, R"({"items":[{"type":"icon","glyph":"A"}]})");
                continue;
            }
            if (brokenPanel) items.panelButton(L"open", L"Open", L"main");
            else if (mode == "host") items.text(host);
            else if (mode == "updating") items.number(++renders);
            else if (mode == "counting") items.button(L"go", std::to_wstring(presses));
            else items.text(L"ok");
            if (mode == "mixed") {
                items.icon(L'\uE76E').number(42.5, L"ms").button(L"go", L"Go");
                items.list().GetObjectAt(2).SetNamedValue(L"color", luardex::JsonValue::CreateStringValue(L"#20C060"));
            }
            luardex::JsonObject result;
            result.SetNamedValue(L"items", items.list());
            respond(message, result);
        } else if (mode == "gated-event" && method == L"search") {
            luardex::log(L"asked");
            raw(message, "{\"results\":[]}");
        } else if (method == L"event" && (mode == "events" || mode == "gated-event")) {
            // Reads no further from the first event until the test goes on.
            if (mode == "gated-event" && !std::exchange(held, true)) gate();
            // What arrived is written to the log, where the test reads it.
            const auto params=message.GetNamedObject(L"params");
            const auto data=params.GetNamedObject(L"data");
            const auto name=params.GetNamedString(L"name");
            if (name==L"theme.changed") luardex::log(data.GetNamedBoolean(L"light") ? L"theme light" : L"theme dark");
            if (name==L"media.changed") luardex::log(L"media "+std::wstring(data.GetNamedString(L"state"))+L" "+
                std::wstring(data.GetNamedString(L"title"))+L" / "+std::wstring(data.GetNamedString(L"artist")));
            if (name==L"window.foreground") luardex::log(L"app "+std::wstring(data.GetNamedString(L"app")));
            if (name==L"power.changed") luardex::log(L"power "+std::wstring(data.GetNamedString(L"source"))+L" "+
                std::to_wstring(static_cast<int>(data.GetNamedNumber(L"percent",-1)))+L" "+
                std::to_wstring(static_cast<int>(data.GetNamedNumber(L"resumes"))));
            if (name==L"network.changed") luardex::log(L"net "+std::wstring(data.GetNamedString(L"connectivity"))+L" "+
                (data.GetNamedBoolean(L"metered")?L"metered":L"free"));
            if (name==L"weather.changed") luardex::log(!data.GetNamedBoolean(L"available")?std::wstring(L"weather none"):
                L"weather "+std::wstring(data.GetNamedString(L"city"))+L" "+
                std::to_wstring(static_cast<int>(data.GetNamedNumber(L"temperature",-999)))+L" "+
                std::to_wstring(data.GetNamedArray(L"days").Size())+L"+"+
                std::to_wstring(data.GetNamedArray(L"hours").Size())+
                (data.GetNamedBoolean(L"stale")?L" stale":L""));
            if (name==L"apps.changed") {
                std::wstring names;
                for (const auto& app : data.GetNamedArray(L"apps")) names += std::wstring(app.GetString()) + L";";
                luardex::log(L"programs " + names);
            }
            if (name==L"display.changed") luardex::log(L"screens "+
                std::to_wstring(static_cast<int>(data.GetNamedNumber(L"count")))+L" "+
                std::to_wstring(static_cast<int>(data.GetNamedNumber(L"width")))+L"x"+
                std::to_wstring(static_cast<int>(data.GetNamedNumber(L"height")))+L" "+
                std::to_wstring(static_cast<int>(data.GetNamedNumber(L"scale"))));
        } else if (method == L"event" && mode == "state") {
            const auto params=message.GetNamedObject(L"params");
            const auto data=params.GetNamedObject(L"data");
            const auto name=params.GetNamedString(L"name");
            if (name==L"settings.changed") greeting=data.GetNamedObject(L"values").GetNamedString(L"greeting");
            if (name==L"theme.changed") {
                theme=data.GetNamedBoolean(L"highContrast")?L"contrast":data.GetNamedBoolean(L"light")?L"light":L"dark";
                theme+=L" "+std::wstring(data.GetNamedString(L"accent"));
            }
        } else if (method == L"quickAction" && (mode == "quick" || mode == "gated-quick")) {
            const std::wstring action{message.GetNamedObject(L"params").GetNamedString(L"id", L"")};
            if (action == L"slow") {
                if (mode == "gated-quick") gate();
                raw(message, "{\"message\":\"done " + std::to_string(++presses) + "\"}");
            } else if (action == L"no") raw(message, R"({"ok":false,"message":"cannot\nnow"})");
            else if (action == L"crash") return 3;
            else std::cout << "{\"jsonrpc\":\"2.0\",\"id\":" << static_cast<int>(message.GetNamedNumber(L"id"))
                << ",\"error\":{\"code\":-32601,\"message\":\"Method not found\"}}\n" << std::flush;
        } else if (method == L"action" && mode == "counting" &&
            message.GetNamedObject(L"params").GetNamedString(L"id", L"") == L"go") {
            ++presses;
            luardex::invalidate();
        } else if (method == L"action" && mode == "flood") {
            for (int i = 0; i < 2000; ++i) luardex::log(L"flood");
        } else if (method == L"shutdown" && mode != "ignore-shutdown") {
            if (mode == "last-words") std::cout << "not a message\n" << std::flush;
            break;
        }
    }
    if (mode == "ignore-shutdown") Sleep(60000);
    return 0;
}
