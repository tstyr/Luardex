#pragma once
// Luardex plugin SDK for C++. API version 0: unstable, may change without keeping old plugins working.
// A plugin is a program that answers JSON-RPC 2.0 messages, one per line, on standard input and output.
#include "luardex_wire.h"
#include <fcntl.h>
#include <io.h>
#include <algorithm>
#include <cstdio>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace luardex {
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

inline constexpr int apiVersion = wire::apiVersion;
inline constexpr std::wstring_view sdkVersion = L"0.2.0-preview.1";
inline constexpr std::wstring_view themeChanged = L"theme.changed";
inline constexpr std::wstring_view settingsChanged = L"settings.changed";

// What to draw. The host accepts at most 8 items.
class Items {
public:
    Items& text(std::wstring_view value) {
        if (!wire::itemText(value, wire::textUnits)) throw std::invalid_argument("invalid text item");
        return add(L"text", [&](JsonObject& item) { set(item, L"text", value); });
    }
    // One glyph of the Windows icon fonts, U+E000 to U+F8FF.
    Items& icon(wchar_t glyph) {
        if (glyph < 0xE000 || glyph > 0xF8FF) throw std::invalid_argument("invalid icon glyph");
        return add(L"icon", [&](JsonObject& item) { set(item, L"glyph", std::wstring_view(&glyph, 1)); });
    }
    Items& number(double value, std::wstring_view unit = {}) {
        if (!std::isfinite(value)) throw std::invalid_argument("non-finite number item");
        if (!unit.empty() && !wire::itemText(unit, wire::unitUnits)) throw std::invalid_argument("invalid number unit");
        return add(L"number", [&](JsonObject& item) {
            item.SetNamedValue(L"value", JsonValue::CreateNumberValue(value));
            if (!unit.empty()) set(item, L"unit", unit);
        });
    }
    // id: 1 to 32 characters of a-z, 0-9, dot, hyphen or underscore. It comes back in action().
    Items& button(std::wstring_view id, std::wstring_view label) {
        if (!wire::buttonId(id)) throw std::invalid_argument("invalid button id");
        if (!wire::itemText(label, wire::labelUnits)) throw std::invalid_argument("invalid button label");
        return add(L"button", [&](JsonObject& item) {
            set(item, L"id", id);
            set(item, L"label", label);
        });
    }
    const JsonArray& list() const { return list_; }

private:
    static void set(JsonObject& item, const wchar_t* key, std::wstring_view value) {
        item.SetNamedValue(key, JsonValue::CreateStringValue(winrt::hstring(value)));
    }
    Items& add(std::wstring_view type, const std::function<void(JsonObject&)>& fill) {
        if (list_.Size() >= wire::maxItems) throw std::invalid_argument("more than eight render items");
        JsonObject item;
        set(item, L"type", type);
        fill(item);
        list_.Append(item);
        return *this;
    }
    JsonArray list_;
};

// What the host said about itself in initialize. A host from before this existed says nothing:
// version is then empty and has() is false for everything.
struct Host {
    std::wstring version;               // Four numbers, such as L"0.1.0.6".
    std::vector<std::wstring> features; // Such as L"topbar", L"theme", L"settings".
    bool has(std::wstring_view feature) const {
        return std::find(features.begin(), features.end(), feature) != features.end();
    }
};

struct Plugin {
    std::function<Items(std::wstring_view target)> render;               // "topbar" or "widget"
    std::function<void(std::wstring_view buttonId)> action;              // A drawn button was pressed.
    std::function<void(std::wstring_view name, const JsonObject& data)> event; // Needs the permission.
    // Called once, before anything else. Check has() here before using something not every host offers.
    std::function<void(const Host& host)> connected;
};

inline void write(const JsonObject& message) {
    message.SetNamedValue(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
    auto bytes = winrt::to_string(message.Stringify());
    if (bytes.size() > wire::lineBytes || wire::tooDeep(bytes)) throw std::length_error("invalid output frame");
    bytes.push_back('\n');
    static std::mutex output;
    const std::lock_guard lock(output);
    std::cout.write(bytes.data(), static_cast<std::streamsize>(bytes.size())).flush();
    if (!std::cout) throw std::runtime_error("plugin output closed");
}
inline void notify(std::wstring_view method, const JsonObject& params = JsonObject{}) {
    JsonObject message;
    message.SetNamedValue(L"method", JsonValue::CreateStringValue(winrt::hstring(method)));
    message.SetNamedValue(L"params", params);
    write(message);
}
inline void log(std::wstring_view text) {
    if (text.size() > 512) {
        text = text.substr(0, 512);
        if (text.back() >= 0xD800 && text.back() <= 0xDBFF) text.remove_suffix(1);
    }
    JsonObject params;
    params.SetNamedValue(L"message", JsonValue::CreateStringValue(winrt::hstring(text)));
    notify(L"log", params);
}
// Asks the host to render again.
inline void invalidate() { notify(L"invalidate"); }

// Serves the host until it says to stop or goes away. Return its result from main().
inline int run(const Plugin& plugin) try {
    struct Apartment {
        Apartment() { winrt::init_apartment(); }
        ~Apartment() { winrt::uninit_apartment(); }
    } apartment;
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 || _setmode(_fileno(stdout), _O_BINARY) == -1) return 1;
    std::cin.tie(nullptr); // Output is serialized separately, including when background threads notify.
    bool initialized = false;
    std::string line;
    while (std::cin) {
        line.clear();
        int byte;
        while ((byte = std::cin.get()) != '\n' && byte != std::char_traits<char>::eof()) {
            if (line.size() <= wire::lineBytes + 1) line.push_back(static_cast<char>(byte));
        }
        if (byte != '\n') break; // EOF without a frame terminator.
        const auto message = wire::parse(line);
        if (!message) continue;
        const auto& [kind, id, method, params] = *message;
        if (kind == wire::Message::Kind::notification) {
            if (method == L"shutdown") break;
            if (!initialized) continue;
            try {
                if (method == L"action" && plugin.action) {
                    const auto button = params.GetNamedString(L"id");
                    if (wire::buttonId(std::wstring_view(button))) plugin.action(std::wstring_view(button));
                } else if (method == L"event" && plugin.event) {
                    const auto name = params.GetNamedString(L"name");
                    if (!name.empty()) plugin.event(std::wstring_view(name), params.GetNamedObject(L"data"));
                }
            } catch (...) {
                log(L"Notification callback or parameters failed");
            }
            continue;
        }
        if (kind != wire::Message::Kind::request) continue;
        JsonObject reply, result;
        reply.SetNamedValue(L"id", JsonValue::CreateNumberValue(id));
        int code = 0;
        const wchar_t* reason = L"";
        try {
            if (method == L"initialize" && !initialized) {
                if (params.GetNamedNumber(L"apiVersion", -1) != apiVersion || params.GetNamedString(L"id", L"").empty()) {
                    code = -32602; reason = L"Invalid initialize parameters";
                } else {
                    if (plugin.connected) {
                        Host host;
                        host.version = params.GetNamedString(L"hostVersion", L"");
                        for (const auto& value : params.GetNamedArray(L"features", JsonArray{}))
                            if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                                host.features.emplace_back(value.GetString());
                        plugin.connected(host);
                    }
                    initialized = true;
                    result.SetNamedValue(L"apiVersion", JsonValue::CreateNumberValue(apiVersion));
                    result.SetNamedValue(L"sdkVersion", JsonValue::CreateStringValue(winrt::hstring(sdkVersion)));
                }
            } else if (method == L"render" && plugin.render) {
                const auto target = params.GetNamedString(L"target", L"");
                if (!initialized || (target != L"topbar" && target != L"widget")) {
                    code = -32602; reason = L"Invalid render state or target";
                } else {
                    result.SetNamedValue(L"items", plugin.render(std::wstring_view(target)).list());
                }
            } else {
                code = -32601; reason = L"Method not found";
            }
        } catch (const std::invalid_argument& invalid) {
            log(winrt::to_hstring(invalid.what()));
            code = -32603; reason = L"Render item validation failed";
        } catch (...) {
            code = -32603; reason = L"Request callback or parameters failed";
        }
        if (code) {
            JsonObject error;
            error.SetNamedValue(L"code", JsonValue::CreateNumberValue(code));
            error.SetNamedValue(L"message", JsonValue::CreateStringValue(reason));
            reply.SetNamedValue(L"error", error);
        } else reply.SetNamedValue(L"result", result);
        write(reply);
    }
    return 0;
} catch (...) {
    return 1;
}
}
