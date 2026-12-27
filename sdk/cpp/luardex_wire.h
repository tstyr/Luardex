#pragma once
// Shared v0 wire validation for the standalone SDK and the native host.
#include <windows.h>
#include <cmath>
#include <cwctype>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>

namespace luardex::wire {
using namespace winrt::Windows::Data::Json;

inline constexpr int apiVersion = 0;
inline constexpr size_t lineBytes = 64 * 1024, maxItems = 8;
inline constexpr int jsonDepth = 32;
inline constexpr size_t textUnits = 128, labelUnits = 32, buttonUnits = 32, unitUnits = 8;
// Launcher search. A longer query is not sent.
inline constexpr size_t searchResults = 8, searchQueryUnits = 256, searchTitleUnits = 80, searchNoteUnits = 160;
// Views. A view also has to fit in one line of lineBytes.
inline constexpr size_t viewNodes = 64, viewEntries = 100, listEntries = 50;
inline constexpr int viewDepth = 6;
inline constexpr double viewMagnitude = 1e9, viewSpacer = 64, sliderSteps = 10000;
// Images and charts, in DIP.
inline constexpr int imageLow = 16, imageHigh = 320, imageSize = 48, chartLow = 24, chartHigh = 160, chartHeight = 48;
inline constexpr size_t fieldUnits = 128, placeholderUnits = 64, chartLeast = 2, chartMost = 120;
inline constexpr size_t gridColumns = 12, gridCells = 84, viewCells = 168, viewImages = 4;
// The height of a row of a grid that asks for taller rows than usual, in DIP.
inline constexpr int gridRowLow = 26, gridRowHigh = 48;
// The one image the host offers: the art of what plays. The plugin never gets it, nor learns whether there is one.
inline constexpr std::wstring_view artworkSource = L"media.artwork";

// "#RRGGBB".
inline std::optional<COLORREF> color(std::wstring_view text) {
    if (text.size() != 7 || text[0] != L'#') return std::nullopt;
    unsigned value = 0;
    for (const wchar_t c : text.substr(1)) {
        if (!iswxdigit(c)) return std::nullopt;
        value = value * 16 + (c <= L'9' ? c - L'0' : (c | 32) - L'a' + 10);
    }
    return RGB((value >> 16) & 255, (value >> 8) & 255, value & 255);
}

inline bool tooDeep(std::string_view bytes) {
    int depth = 0;
    bool quoted = false, escaped = false;
    for (char c : bytes) {
        if (quoted) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') quoted = false;
        } else if (c == '"') quoted = true;
        else if (c == '{' || c == '[') {
            if (++depth > jsonDepth) return true;
        } else if (c == '}' || c == ']') --depth;
    }
    return false;
}

inline std::optional<std::wstring> wide(std::string_view bytes) {
    if (bytes.empty()) return std::wstring{};
    if (bytes.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) return std::nullopt;
    const auto size = static_cast<int>(bytes.size());
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), size, nullptr, 0);
    if (!needed) return std::nullopt;
    std::wstring result(static_cast<size_t>(needed), L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), size, result.data(), needed)) return std::nullopt;
    return result;
}

inline bool integral(double number, int low, int high) {
    return std::isfinite(number) && number >= low && number <= high && std::trunc(number) == number;
}

// Text that may be empty, such as what a field holds.
inline bool plainText(std::wstring_view value, size_t limit) {
    if (value.size() > limit) return false;
    for (auto c : value) if (c < 32 || c == 127) return false;
    return true;
}

inline bool itemText(std::wstring_view value, size_t limit) { return !value.empty() && plainText(value, limit); }

inline bool buttonId(std::wstring_view id) {
    if (!itemText(id, buttonUnits)) return false;
    for (auto c : id) {
        if (!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'.' || c == L'-' || c == L'_'))
            return false;
    }
    return true;
}

struct Message {
    enum class Kind { response, failure, notification, request };
    Kind kind{Kind::notification};
    int id{};
    std::wstring method;
    JsonObject body{nullptr};
};

inline std::optional<Message> parse(std::string_view bytes) {
    if (!bytes.empty() && bytes.back() == '\r') bytes.remove_suffix(1);
    if (bytes.size() > lineBytes || bytes.starts_with("\xEF\xBB\xBF") || tooDeep(bytes)) return std::nullopt;
    const auto text = wide(bytes);
    if (!text) return std::nullopt;
    try {
        JsonObject object{nullptr};
        if (!JsonObject::TryParse(*text, object) || object.GetNamedString(L"jsonrpc", L"") != L"2.0")
            return std::nullopt;
        const bool hasId = object.HasKey(L"id");
        const bool result = object.HasKey(L"result");
        const bool error = object.HasKey(L"error");
        Message message;
        if (hasId) {
            const auto id = object.GetNamedNumber(L"id");
            if (!integral(id, 1, (std::numeric_limits<int>::max)())) return std::nullopt;
            message.id = static_cast<int>(id);
        }
        if (object.HasKey(L"method")) {
            if (result || error) return std::nullopt;
            message.method = object.GetNamedString(L"method");
            if (message.method.empty()) return std::nullopt;
            message.kind = hasId ? Message::Kind::request : Message::Kind::notification;
            message.body = object.HasKey(L"params") ? object.GetNamedObject(L"params") : JsonObject{};
        } else {
            if (!hasId || result == error || object.HasKey(L"params")) return std::nullopt;
            message.kind = result ? Message::Kind::response : Message::Kind::failure;
            message.body = object.GetNamedObject(result ? L"result" : L"error");
            if (error && (!integral(message.body.GetNamedNumber(L"code"), (std::numeric_limits<int>::min)(),
                (std::numeric_limits<int>::max)()) || message.body.GetNamedValue(L"message").ValueType() != JsonValueType::String))
                return std::nullopt;
        }
        return message;
    } catch (const winrt::hresult_error&) {
        return std::nullopt;
    }
}
}
