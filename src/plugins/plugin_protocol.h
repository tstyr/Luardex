#pragma once
#include "core/common.h"
#include <optional>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

// JSON-RPC 2.0, one UTF-8 message per line over the plugin's standard input and output.
namespace dx {
inline constexpr size_t pluginLineBytes=64*1024;
inline constexpr size_t pluginMaxItems=8;
inline constexpr int pluginJsonDepth=32;

// Looked at before the parser, so that its recursion is never given thousands of levels.
bool pluginJsonTooDeep(std::string_view json);

std::optional<std::wstring> pluginWide(std::string_view utf8); // Empty for invalid UTF-8.
std::string pluginUtf8(std::wstring_view text);

std::string pluginRequest(int id,std::wstring_view method,const winrt::Windows::Data::Json::JsonObject& params);
std::string pluginNotification(std::wstring_view method,const winrt::Windows::Data::Json::JsonObject& params);

struct PluginMessage {
    enum class Kind { response, failure, notification, request };
    Kind kind{Kind::notification};
    double id{};
    std::wstring method;                                    // notification and request
    winrt::Windows::Data::Json::JsonObject body{nullptr};   // result, error or params; never null
};
std::optional<PluginMessage> parsePluginMessage(std::string_view line);

// What a plugin may ask to have drawn. The host draws it; a plugin never touches a window of the app.
enum class PluginItemType { text, icon, number, button };
struct PluginItem {
    PluginItemType type{PluginItemType::text};
    std::wstring text; // Text, button label, icon glyph, or the unit of a number.
    std::wstring id;   // Button only.
    double value{};    // Number only.
    std::optional<COLORREF> color;
    bool operator==(const PluginItem&) const=default;
};
// The whole list is refused if one item is invalid, so that a mistake is not half drawn.
std::optional<std::vector<PluginItem>> parsePluginItems(const winrt::Windows::Data::Json::JsonObject& result,
    std::wstring& error);
}
