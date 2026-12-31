#include "update/state.h"
#include "core/storage.h"
#include "update/files.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace dx::update {
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
namespace {
constexpr const char* states[] = {"idle", "checking", "available", "downloading", "verifying", "staging", "ready",
    "applying", "health-checking", "completed", "failed", "rolling-back"};

std::optional<JsonObject> readJson(const fs::path& path) {
    const auto bytes = readSmallFile(path, 64 * 1024);
    if (!bytes) return std::nullopt;
    JsonObject json;
    if (!JsonObject::TryParse(wide(*bytes), json)) return std::nullopt;
    return json;
}
std::wstring textOr(const JsonObject& json, const wchar_t* key) {
    return json.HasKey(key) && json.GetNamedValue(key).ValueType() == JsonValueType::String
        ? std::wstring{json.GetNamedString(key)} : std::wstring{};
}
double numberOr(const JsonObject& json, const wchar_t* key) {
    if (!json.HasKey(key) || json.GetNamedValue(key).ValueType() != JsonValueType::Number) return 0;
    const double value = json.GetNamedNumber(key);
    return value >= 0 && value < 9e15 ? value : 0;
}
bool flagOr(const JsonObject& json, const wchar_t* key, bool otherwise) {
    return json.HasKey(key) && json.GetNamedValue(key).ValueType() == JsonValueType::Boolean
        ? json.GetNamedBoolean(key) : otherwise;
}
void setText(JsonObject& json, const wchar_t* key, const std::wstring& value) {
    json.SetNamedValue(key, JsonValue::CreateStringValue(value));
}
void setNumber(JsonObject& json, const wchar_t* key, double value) {
    json.SetNamedValue(key, JsonValue::CreateNumberValue(value));
}
void setFlag(JsonObject& json, const wchar_t* key, bool value) {
    json.SetNamedValue(key, JsonValue::CreateBooleanValue(value));
}
}
const wchar_t* channelName(Channel channel) {
    return channel == Channel::stable ? L"stable" : channel == Channel::preview ? L"preview" : L"nightly";
}
std::optional<Channel> parseChannel(std::wstring_view name) {
    for (const auto channel : {Channel::stable, Channel::preview, Channel::nightly})
        if (name == channelName(channel)) return channel;
    return std::nullopt;
}
const char* stateName(State state) { return states[static_cast<size_t>(state)]; }
std::optional<State> parseState(std::string_view name) {
    for (size_t i = 0; i < std::size(states); ++i)
        if (name == states[i]) return static_cast<State>(i);
    return std::nullopt;
}
bool busyState(State state) {
    return state == State::checking || state == State::downloading || state == State::verifying ||
        state == State::staging || state == State::applying || state == State::healthChecking ||
        state == State::rollingBack;
}
Preferences loadPreferences(const fs::path& data) {
    Preferences preferences;
    const auto json = readJson(data / L"update-settings.json");
    if (!json) return preferences;
    try {
        if (const auto channel = parseChannel(textOr(*json, L"channel"))) preferences.channel = *channel;
        preferences.checkAtStartup = flagOr(*json, L"checkAtStartup", preferences.checkAtStartup);
        preferences.autoDownload = flagOr(*json, L"autoDownload", preferences.autoDownload);
        preferences.notify = flagOr(*json, L"notify", preferences.notify);
    } catch (const winrt::hresult_error&) {}
    return preferences;
}
bool savePreferences(const fs::path& data, const Preferences& preferences) {
    JsonObject json;
    setText(json, L"channel", channelName(preferences.channel));
    setFlag(json, L"checkAtStartup", preferences.checkAtStartup);
    setFlag(json, L"autoDownload", preferences.autoDownload);
    setFlag(json, L"notify", preferences.notify);
    return atomicWrite(data / L"update-settings.json", utf8(std::wstring{json.Stringify()}));
}
Status loadStatus(const fs::path& data) {
    Status status;
    const auto json = readJson(data / L"update-status.json");
    if (!json) return status;
    try {
        if (const auto state = parseState(utf8(textOr(*json, L"state")))) status.state = *state;
        status.current = textOr(*json, L"current");
        status.latest = textOr(*json, L"latest");
        status.previous = textOr(*json, L"previous");
        status.notes = textOr(*json, L"notes");
        status.releaseUrl = textOr(*json, L"releaseUrl");
        status.message = textOr(*json, L"message");
        status.checkedAt = static_cast<long long>(numberOr(*json, L"checkedAt"));
        status.received = static_cast<unsigned long long>(numberOr(*json, L"received"));
        status.total = static_cast<unsigned long long>(numberOr(*json, L"total"));
        status.installable = flagOr(*json, L"installable", false);
    } catch (const winrt::hresult_error&) {
        return {};
    }
    return status;
}
bool saveStatus(const fs::path& data, const Status& status) {
    JsonObject json;
    setText(json, L"state", wide(stateName(status.state)));
    setText(json, L"current", status.current);
    setText(json, L"latest", status.latest);
    setText(json, L"previous", status.previous);
    setText(json, L"notes", status.notes);
    setText(json, L"releaseUrl", status.releaseUrl);
    setText(json, L"message", status.message);
    setNumber(json, L"checkedAt", static_cast<double>(status.checkedAt));
    setNumber(json, L"received", static_cast<double>(status.received));
    setNumber(json, L"total", static_cast<double>(status.total));
    setFlag(json, L"installable", status.installable);
    const auto bytes = utf8(std::wstring{json.Stringify()});
    if (bytes.empty()) return false; // Text that is no UTF-16. The status before it stays.
    // The application may hold the old file for the instant it reads it, which makes a replace fail.
    for (int attempt = 0; ; ++attempt) {
        if (atomicWrite(data / L"update-status.json", bytes)) return true;
        if (attempt == 4) return false;
        Sleep(20);
    }
}
}
