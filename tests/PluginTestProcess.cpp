// A plugin that misbehaves on request: the first line of mode.txt in its folder says how.
#include "luardex_view.h" // First, as an author might: the header has to stand on its own.
#include "luardex_plugin.h"

#include <fstream>
#include <chrono>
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
    if (!reached || !release) std::exit(7);
    SetEvent(reached);
    WaitForSingleObject(release, 15000);
    CloseHandle(reached);
    CloseHandle(release);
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
    winrt::init_apartment();
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    std::string line;
    std::jthread updates;
    int renders = 0;
    int presses = 0;
    std::wstring greeting=L"none", theme=L"none";
    std::wstring host=L"none";
    bool rendered=false;
    bool initialReceived=false;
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
            respond(message, result);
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
        } else if (method == L"render") {
            if (mode == "gated-render") gate();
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
            if (mode == "host") items.text(host);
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
        } else if (method == L"event" && mode == "state") {
            const auto params=message.GetNamedObject(L"params");
            const auto data=params.GetNamedObject(L"data");
            const auto name=params.GetNamedString(L"name");
            if (name==L"settings.changed") greeting=data.GetNamedObject(L"values").GetNamedString(L"greeting");
            if (name==L"theme.changed") {
                theme=data.GetNamedBoolean(L"highContrast")?L"contrast":data.GetNamedBoolean(L"light")?L"light":L"dark";
                theme+=L" "+std::wstring(data.GetNamedString(L"accent"));
            }
        } else if (method == L"action" && mode == "counting" &&
            message.GetNamedObject(L"params").GetNamedString(L"id", L"") == L"go") {
            ++presses;
            luardex::invalidate();
        } else if (method == L"action" && mode == "flood") {
            for (int i = 0; i < 2000; ++i) luardex::log(L"flood");
        } else if (method == L"shutdown" && mode != "ignore-shutdown") {
            break;
        }
    }
    if (mode == "ignore-shutdown") Sleep(60000);
    return 0;
}
