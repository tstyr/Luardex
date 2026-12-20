#pragma once
// Luardex plugin SDK for C++. API version 0: unstable, may change without keeping old plugins working.
// A plugin is a program that answers JSON-RPC 2.0 messages, one per line, on standard input and output.
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <cstdio>
#include <functional>
#include <iostream>
#include <string>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace luardex {
using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

inline constexpr int apiVersion = 0;

// What to draw. The host accepts at most 8 items.
class Items {
public:
    Items& text(std::wstring_view value) { return add(L"text", [&](JsonObject& item) { set(item, L"text", value); }); }
    // One glyph of the Windows icon fonts, U+E000 to U+F8FF.
    Items& icon(wchar_t glyph) {
        return add(L"icon", [&](JsonObject& item) { set(item, L"glyph", std::wstring_view(&glyph, 1)); });
    }
    Items& number(double value, std::wstring_view unit = {}) {
        return add(L"number", [&](JsonObject& item) {
            item.SetNamedValue(L"value", JsonValue::CreateNumberValue(value));
            if (!unit.empty()) set(item, L"unit", unit);
        });
    }
    // id: 1 to 32 characters of a-z, 0-9, dot, hyphen or underscore. It comes back in action().
    Items& button(std::wstring_view id, std::wstring_view label) {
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
        JsonObject item;
        set(item, L"type", type);
        fill(item);
        list_.Append(item);
        return *this;
    }
    JsonArray list_;
};

struct Plugin {
    std::function<Items(std::wstring_view target)> render;               // "topbar" or "widget"
    std::function<void(std::wstring_view buttonId)> action;              // A drawn button was pressed.
    std::function<void(std::wstring_view name, const JsonObject& data)> event; // Needs the permission.
};

inline void write(const JsonObject& message) {
    message.SetNamedValue(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
    std::cout << winrt::to_string(message.Stringify()) << '\n' << std::flush;
}
inline void notify(std::wstring_view method, const JsonObject& params = JsonObject{}) {
    JsonObject message;
    message.SetNamedValue(L"method", JsonValue::CreateStringValue(winrt::hstring(method)));
    message.SetNamedValue(L"params", params);
    write(message);
}
inline void log(std::wstring_view text) {
    JsonObject params;
    params.SetNamedValue(L"message", JsonValue::CreateStringValue(winrt::hstring(text)));
    notify(L"log", params);
}
// Asks the host to render again.
inline void invalidate() { notify(L"invalidate"); }

// Serves the host until it says to stop or goes away. Return its result from main().
inline int run(const Plugin& plugin) {
    winrt::init_apartment();
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    std::string line;
    while (std::getline(std::cin, line)) {
        JsonObject message{nullptr};
        if (!JsonObject::TryParse(winrt::to_hstring(line), message)) continue;
        const std::wstring method{message.GetNamedString(L"method", L"")};
        const auto params = message.HasKey(L"params") ? message.GetNamedObject(L"params") : JsonObject{};
        if (method == L"shutdown") break;
        if (method == L"action") {
            if (plugin.action) plugin.action(std::wstring_view(params.GetNamedString(L"id", L"")));
            continue;
        }
        if (method == L"event") {
            if (plugin.event) {
                const auto data = params.HasKey(L"data") ? params.GetNamedObject(L"data") : JsonObject{};
                plugin.event(std::wstring_view(params.GetNamedString(L"name", L"")), data);
            }
            continue;
        }
        if (!message.HasKey(L"id")) continue; // An unknown notification.
        JsonObject reply, result;
        reply.SetNamedValue(L"id", message.GetNamedValue(L"id"));
        if (method == L"initialize") {
            result.SetNamedValue(L"apiVersion", JsonValue::CreateNumberValue(apiVersion));
        } else if (method == L"render" && plugin.render) {
            result.SetNamedValue(L"items", plugin.render(std::wstring_view(params.GetNamedString(L"target", L""))).list());
        } else {
            JsonObject error;
            error.SetNamedValue(L"code", JsonValue::CreateNumberValue(-32601));
            error.SetNamedValue(L"message", JsonValue::CreateStringValue(L"Method not found"));
            reply.SetNamedValue(L"error", error);
            write(reply);
            continue;
        }
        reply.SetNamedValue(L"result", result);
        write(reply);
    }
    return 0;
}
}
