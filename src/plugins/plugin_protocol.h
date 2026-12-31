#pragma once
#include "core/common.h"
#include "../../sdk/cpp/luardex_wire.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

// JSON-RPC 2.0, one UTF-8 message per line over the plugin's standard input and output.
namespace dx {
inline constexpr size_t pluginLineBytes=luardex::wire::lineBytes;
inline constexpr size_t pluginMaxItems=luardex::wire::maxItems;
inline constexpr int pluginJsonDepth=luardex::wire::jsonDepth;

// Looked at before the parser, so that its recursion is never given thousands of levels.
bool pluginJsonTooDeep(std::string_view json);

std::optional<std::wstring> pluginWide(std::string_view utf8); // Empty for invalid UTF-8.
std::string pluginUtf8(std::wstring_view text);

std::string pluginRequest(int id,std::wstring_view method,const winrt::Windows::Data::Json::JsonObject& params);
std::string pluginNotification(std::wstring_view method,const winrt::Windows::Data::Json::JsonObject& params);

using PluginMessage = luardex::wire::Message;
std::optional<PluginMessage> parsePluginMessage(std::string_view line);

// What a plugin may ask to have drawn. The host draws it; a plugin never touches a window of the app.
enum class PluginItemType { text, icon, number, button };
struct PluginItem {
    PluginItemType type{PluginItemType::text};
    std::wstring text; // Text, button label, icon glyph, or the unit of a number.
    std::wstring id;   // Button only.
    double value{};    // Number only.
    std::optional<COLORREF> color;
    std::wstring panel; // Button only: the panel that pressing it opens. Empty: the plugin is told instead.
    // Button only: a glyph of the Windows icon fonts that is drawn before the label, or 0 for none.
    wchar_t glyph{};
    bool operator==(const PluginItem&) const=default;
};
// A candidate a plugin offers in the launcher search. Choosing it only tells the plugin its id.
struct PluginSearchResult {
    std::wstring id,title,note,category; // note and category may be empty.
    wchar_t glyph{};                     // From the Windows icon fonts, or 0.
    bool operator==(const PluginSearchResult&) const=default;
};
// Refused as a whole, like items. Ids are unique within an answer.
std::optional<std::vector<PluginSearchResult>> parsePluginSearch(const winrt::Windows::Data::Json::JsonObject& result,
    std::wstring& error);

// The whole list is refused if one item is invalid, so that a mistake is not half drawn.
std::optional<std::vector<PluginItem>> parsePluginItems(const winrt::Windows::Data::Json::JsonObject& result,
    std::wstring& error);
}
