#pragma once
// Luardex plugin SDK for C++. API version 0: unstable, may change without keeping old plugins working.
// A plugin is a program that answers JSON-RPC 2.0 messages, one per line, on standard input and output.
#include "luardex_view.h"
#include "luardex_wire.h"
#include <fcntl.h>
#include <io.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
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
inline constexpr std::wstring_view sdkVersion = L"0.15.0-preview.1";
// The names of the events. luardex_data.h reads each into C++ values and calls one function for each.
inline constexpr std::wstring_view themeChanged = L"theme.changed";
inline constexpr std::wstring_view settingsChanged = L"settings.changed";
// Sent only with the events:media and events:window permissions. Call invalidate() to be drawn again.
inline constexpr std::wstring_view mediaChanged = L"media.changed";
inline constexpr std::wstring_view windowForeground = L"window.foreground";
// Sent only with the events:power and events:display permissions. Call invalidate() to be drawn again.
inline constexpr std::wstring_view powerChanged = L"power.changed";
inline constexpr std::wstring_view displayChanged = L"display.changed";
// Sent only with the events:network and events:apps permissions. Call invalidate() to be drawn again.
inline constexpr std::wstring_view networkChanged = L"network.changed";
inline constexpr std::wstring_view appsChanged = L"apps.changed";
// Sent only with the events:weather permission. Call invalidate() to be drawn again.
inline constexpr std::wstring_view weatherChanged = L"weather.changed";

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
    // glyph: one of the Windows icon fonts, U+E000 to U+F8FF, drawn before the label, or 0 for none. A host without
    // the feature "topbar-button-glyph" draws the label alone: check has() of the Host, and say in the label there
    // what the glyph would have said. color: "#RRGGBB" for the glyph and the label, or empty for the theme's text.
    Items& button(std::wstring_view id, std::wstring_view label, wchar_t glyph = 0, std::wstring_view color = {}) {
        if (!wire::buttonId(id)) throw std::invalid_argument("invalid button id");
        if (!wire::itemText(label, wire::labelUnits)) throw std::invalid_argument("invalid button label");
        if (glyph && (glyph < 0xE000 || glyph > 0xF8FF)) throw std::invalid_argument("invalid button glyph");
        if (!color.empty() && !wire::color(color)) throw std::invalid_argument("invalid button color");
        return add(L"button", [&](JsonObject& item) {
            set(item, L"id", id);
            set(item, L"label", label);
            if (glyph) set(item, L"glyph", std::wstring_view(&glyph, 1));
            if (!color.empty()) set(item, L"color", color);
        });
    }
    // A button that opens a panel of this plugin. A host without panels sends action(id) instead.
    Items& panelButton(std::wstring_view id, std::wstring_view label, std::wstring_view panel, wchar_t glyph = 0,
        std::wstring_view color = {}) {
        if (!wire::buttonId(panel)) throw std::invalid_argument("invalid panel id");
        button(id, label, glyph, color);
        auto added = list_.GetObjectAt(list_.Size() - 1); // The same object as in the list.
        set(added, L"panel", panel);
        return *this;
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

// Candidates for the launcher search, at most 8. Plugins need "search" in contributes and the
// "launcher:query" permission.
class Results {
public:
    // id: as for a button; it comes back in activate(). description, category and glyph may be left out.
    Results& add(std::wstring_view id, std::wstring_view title, std::wstring_view description = {},
        std::wstring_view category = {}, wchar_t glyph = 0) {
        if (list_.Size() >= wire::searchResults) throw std::invalid_argument("more than eight search results");
        if (!wire::buttonId(id)) throw std::invalid_argument("invalid result id");
        if (!wire::itemText(title, wire::searchTitleUnits)) throw std::invalid_argument("invalid result title");
        if (!description.empty() && !wire::itemText(description, wire::searchNoteUnits))
            throw std::invalid_argument("invalid result description");
        if (!category.empty() && !wire::itemText(category, wire::labelUnits))
            throw std::invalid_argument("invalid result category");
        if (glyph && (glyph < 0xE000 || glyph > 0xF8FF)) throw std::invalid_argument("invalid icon glyph");
        JsonObject result;
        const auto set = [&](const wchar_t* key, std::wstring_view value) {
            if (!value.empty()) result.SetNamedValue(key, JsonValue::CreateStringValue(winrt::hstring(value)));
        };
        set(L"id", id);
        set(L"title", title);
        set(L"description", description);
        set(L"category", category);
        if (glyph) set(L"glyph", std::wstring_view(&glyph, 1));
        list_.Append(result);
        return *this;
    }
    const JsonArray& list() const { return list_; }

private:
    JsonArray list_;
};

// What the host said about itself in initialize. A host from before this existed says nothing:
// version is then empty and has() is false for everything.
struct Host {
    std::wstring version;               // Four numbers, such as L"0.1.0.6".
    std::vector<std::wstring> features; // Such as L"topbar", L"theme", L"settings".
    // With "data-folder": the folder for this plugin's own files, in the profile of the application, which an update
    // or the removal of the plugin leaves. Make it before the first write. Empty when none is given, and then a
    // plugin decides for itself where to keep them. Its path holds the name of the user: do not log it.
    std::filesystem::path dataFolder;
    bool has(std::wstring_view feature) const {
        return std::find(features.begin(), features.end(), feature) != features.end();
    }
};

// Something the user did with a part of a panel or a widget; one of panel and widget names it. number is set
// for a slider, on for a toggle, item for a list and text for a field, which may be empty; none of them for a
// button. committed: Enter was pressed in the field. Without it, the user is still typing in a live one.
struct Input {
    std::wstring panel, id;
    std::optional<double> number;
    std::optional<bool> on;
    std::wstring item;
    std::wstring widget;
    std::optional<std::wstring> text;
    bool committed = false;
};

// The room for the parts of a widget, in the units of the sizes in a view.
struct Size {
    int width = 0, height = 0;
};
namespace detail {
inline thread_local std::optional<Size> widgetSize;
inline thread_local std::wstring widgetStyle;
struct WidgetSizeScope {
    explicit WidgetSizeScope(const JsonObject& params) {
        widgetStyle = params.GetNamedString(L"style", L"");
        if (!params.HasKey(L"size")) return;
        const auto size = params.GetNamedObject(L"size");
        const double width = size.GetNamedNumber(L"width"), height = size.GetNamedNumber(L"height");
        constexpr int most = 100000;
        if (wire::integral(width, 0, most) && wire::integral(height, 0, most))
            widgetSize = Size{static_cast<int>(width), static_cast<int>(height)};
    }
    ~WidgetSizeScope() {
        widgetSize.reset();
        widgetStyle.clear();
    }
    WidgetSizeScope(const WidgetSizeScope&) = delete;
    WidgetSizeScope& operator=(const WidgetSizeScope&) = delete;
};
}
// The room of the widget that is being drawn: call it from the widget() callback, on its thread. Nothing anywhere
// else, and from a host without the feature "widget-size". widget() is asked again when the room changes.
inline std::optional<Size> widgetSize() { return detail::widgetSize; }
// Likewise the id of the look the user picked, of the "styles" the manifest gives the widget. Empty from a host
// without the feature "widget-style", which offers none: draw the first one then.
inline std::wstring widgetStyle() { return detail::widgetStyle; }

// What a quick action did. message is shown to the user in one line.
struct ActionResult {
    bool ok = true;
    std::wstring message;
};

// query is valid only for the duration of the callback. Do not store or log it.
struct SearchRequest {
    std::wstring_view query;
    std::uint64_t generation;
    std::size_t limit;
};

namespace detail {
inline std::optional<std::uint64_t> searchGeneration(const JsonObject& params, bool required = false) {
    if (!required && !params.HasKey(L"generation")) return 0;
    const double number = params.GetNamedNumber(L"generation", -1);
    // JSON numbers pass through a double. Larger consecutive integers are indistinguishable.
    if (!std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::trunc(number) != number)
        return {};
    return static_cast<std::uint64_t>(number);
}
inline JsonArray limitedResults(const Results& results, std::size_t limit) {
    if (results.list().Size() <= limit) return results.list();
    JsonArray first;
    for (std::uint32_t i = 0; i < limit; ++i) first.Append(results.list().GetAt(i));
    return first;
}
}

struct Plugin {
    std::function<Items(std::wstring_view target)> render;               // "topbar" or "widget"
    std::function<void(std::wstring_view buttonId)> action;              // A drawn button was pressed.
    std::function<void(std::wstring_view name, const JsonObject& data)> event; // Needs the permission.
    // Called once, before anything else. Check has() here before using something not every host offers.
    std::function<void(const Host& host)> connected;
    // Panels need "panel" in contributes. panel() draws an open one and is asked again after invalidate().
    std::function<View(std::wstring_view panel)> panel;
    std::function<void(std::wstring_view panel, bool open)> panelState; // It was opened or closed.
    // A part of a panel or widget was used. Return quickly: it is drawn only after this returns. Without it,
    // action() still receives the ids of pressed buttons.
    std::function<void(const Input& input)> input;
    // Widgets need "widgets" in the manifest. widget() draws one that is on screen and is asked again after
    // invalidate(), at most once a second unless it was just used. settings is as in "settings.changed" for
    // that widget, and empty if it declares none.
    std::function<View(std::wstring_view widget, const JsonObject& settings)> widget;
    std::function<void(std::wstring_view widget, bool shown)> widgetState; // It came on screen or left it.
    // The launcher search. search() is given what was typed: return quickly, an answer after half a second is
    // dropped, and do not log or keep the text. activate() is called with the id of a result that was chosen.
    std::function<Results(std::wstring_view query)> search;
    std::function<void(std::wstring_view id)> activate;
    // One of "quickActions" in the manifest was used. Answer within three seconds. A plugin that offers nothing
    // else is started for it and ended half a minute after the last one, so keep what must survive in a file.
    std::function<ActionResult(std::wstring_view id)> quickAction;
    // Optional replacements for search and activate. A legacy request without a generation uses zero.
    std::function<Results(const SearchRequest& request)> searchWithContext;
    std::function<void(std::wstring_view id, std::uint64_t generation)> activateWithContext;
    // Same thread as search: releases per-generation work after search returns, never interrupts it.
    std::function<void(std::uint64_t generation)> cancelSearch;
};

// Thrown by everything that writes to the host once the host has gone.
struct OutputClosed : std::runtime_error {
    OutputClosed() : std::runtime_error("plugin output closed") {}
};

inline void write(const JsonObject& message) {
    message.SetNamedValue(L"jsonrpc", JsonValue::CreateStringValue(L"2.0"));
    auto bytes = winrt::to_string(message.Stringify());
    if (bytes.size() > wire::lineBytes || wire::tooDeep(bytes)) throw std::length_error("invalid output frame");
    bytes.push_back('\n');
    static std::mutex output;
    const std::lock_guard lock(output);
    std::cout.write(bytes.data(), static_cast<std::streamsize>(bytes.size())).flush();
    if (!std::cout) throw OutputClosed();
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
                if (method == L"action") {
                    const auto part = params.GetNamedString(L"id");
                    if (!wire::buttonId(std::wstring_view(part))) continue;
                    if ((params.HasKey(L"panel") || params.HasKey(L"widget")) && plugin.input) {
                        Input input;
                        input.panel = params.GetNamedString(L"panel", L"");
                        input.widget = params.GetNamedString(L"widget", L"");
                        input.id = part;
                        input.item = params.GetNamedString(L"item", L"");
                        if (params.HasKey(L"value")) {
                            const auto value = params.GetNamedValue(L"value");
                            if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::Boolean)
                                input.on = value.GetBoolean();
                            else input.number = value.GetNumber();
                        }
                        if (params.HasKey(L"text")) {
                            input.text = std::wstring(params.GetNamedString(L"text"));
                            input.committed = params.GetNamedBoolean(L"committed", false);
                        }
                        plugin.input(input);
                    } else if (plugin.action && !params.HasKey(L"value") && !params.HasKey(L"item") &&
                        !params.HasKey(L"text")) {
                        plugin.action(std::wstring_view(part));
                    }
                } else if ((method == L"panel.opened" || method == L"panel.closed") && plugin.panelState) {
                    const auto panel = params.GetNamedString(L"panel");
                    if (wire::buttonId(std::wstring_view(panel)))
                        plugin.panelState(std::wstring_view(panel), method == L"panel.opened");
                } else if ((method == L"widget.shown" || method == L"widget.hidden") && plugin.widgetState) {
                    const auto widget = params.GetNamedString(L"widget");
                    if (wire::buttonId(std::wstring_view(widget)))
                        plugin.widgetState(std::wstring_view(widget), method == L"widget.shown");
                } else if (method == L"search.cancel" && plugin.cancelSearch) {
                    if (const auto generation = detail::searchGeneration(params, true)) plugin.cancelSearch(*generation);
                } else if (method == L"search.activate" && (plugin.activateWithContext || plugin.activate)) {
                    const auto chosen = params.GetNamedString(L"id");
                    const auto generation = detail::searchGeneration(params);
                    if (!wire::buttonId(std::wstring_view(chosen)) || !generation)
                        continue;
                    if (plugin.activateWithContext)
                        plugin.activateWithContext(std::wstring_view(chosen), *generation);
                    else plugin.activate(std::wstring_view(chosen));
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
                        const std::filesystem::path folder{std::wstring(params.GetNamedString(L"dataFolder", L""))};
                        if (folder.is_absolute()) host.dataFolder = folder;
                        for (const auto& value : params.GetNamedArray(L"features", JsonArray{}))
                            if (value.ValueType() == winrt::Windows::Data::Json::JsonValueType::String)
                                host.features.emplace_back(value.GetString());
                        plugin.connected(host);
                    }
                    initialized = true;
                    result.SetNamedValue(L"apiVersion", JsonValue::CreateNumberValue(apiVersion));
                    result.SetNamedValue(L"sdkVersion", JsonValue::CreateStringValue(winrt::hstring(sdkVersion)));
                }
            } else if (method == L"quickAction" && plugin.quickAction) {
                const auto action = params.GetNamedString(L"id", L"");
                if (!initialized || !wire::buttonId(std::wstring_view(action))) {
                    code = -32602; reason = L"Invalid state or quick action id";
                } else {
                    const auto done = plugin.quickAction(std::wstring_view(action));
                    result.SetNamedValue(L"ok", JsonValue::CreateBooleanValue(done.ok));
                    if (!done.message.empty())
                        result.SetNamedValue(L"message", JsonValue::CreateStringValue(winrt::hstring(done.message)));
                }
            } else if (method == L"search" && (plugin.searchWithContext || plugin.search)) {
                const auto query = params.GetNamedString(L"query", L"");
                const auto generation = detail::searchGeneration(params);
                const double limit = params.HasKey(L"limit") ? params.GetNamedNumber(L"limit", -1)
                    : static_cast<double>(wire::searchResults);
                if (!initialized || query.empty() || query.size() > wire::searchQueryUnits ||
                    !generation || !wire::integral(limit, 1, static_cast<int>(wire::searchResults))) {
                    code = -32602; reason = L"Invalid search state or parameters";
                } else {
                    const SearchRequest request{std::wstring_view(query), *generation,
                        static_cast<std::size_t>(limit)};
                    const auto results = plugin.searchWithContext ? plugin.searchWithContext(request)
                        : plugin.search(request.query);
                    result.SetNamedValue(L"results", detail::limitedResults(results, request.limit));
                }
            } else if (method == L"render" && plugin.panel && params.GetNamedString(L"target", L"") == L"panel") {
                const auto panel = params.GetNamedString(L"panel", L"");
                if (!initialized || !wire::buttonId(std::wstring_view(panel))) {
                    code = -32602; reason = L"Invalid render state or panel";
                } else {
                    result = plugin.panel(std::wstring_view(panel)).result();
                }
            } else if (method == L"render" && plugin.widget && params.GetNamedString(L"target", L"") == L"widget" &&
                params.HasKey(L"widget")) {
                const auto widget = params.GetNamedString(L"widget", L"");
                if (!initialized || !wire::buttonId(std::wstring_view(widget))) {
                    code = -32602; reason = L"Invalid render state or widget";
                } else {
                    const detail::WidgetSizeScope room(params);
                    result = plugin.widget(std::wstring_view(widget), params.GetNamedObject(L"settings", JsonObject{}))
                        .result();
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
        try {
            write(reply);
        } catch (const std::length_error&) {
            // Too large for one message; nothing was written. Say so instead of leaving without a word.
            log(L"The reply is larger than one message may be");
            JsonObject error, refused;
            error.SetNamedValue(L"code", JsonValue::CreateNumberValue(-32603));
            error.SetNamedValue(L"message", JsonValue::CreateStringValue(L"Response too large"));
            refused.SetNamedValue(L"id", JsonValue::CreateNumberValue(id));
            refused.SetNamedValue(L"error", error);
            write(refused);
        }
    }
    return 0;
} catch (...) {
    return 1;
}
}
