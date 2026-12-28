#pragma once
#include "plugins/plugin_protocol.h"
#include <variant>

namespace dx {
struct PluginManifest;
using PluginValue=std::variant<bool,std::wstring,double>;
struct PluginField {
    enum class Type { boolean, text, number, integer, choice };
    Type type{};
    std::wstring key,label;
    PluginValue initial;
    double low{-1000000000},high{1000000000};
    size_t maxLength{128};
    std::vector<std::wstring> choices;
    std::vector<std::wstring> shownChoices; // How each choice reads in the settings, in the same order; no two alike.
    bool operator==(const PluginField&) const=default;
};
struct PluginSettings {
    int version{};
    std::vector<PluginField> fields;
    std::wstring textProblem; // As PluginManifest::textProblem, for the labels and choices.
    bool operator==(const PluginSettings&) const=default;
};
inline constexpr size_t pluginFieldLimit=8;
// Nothing for a definition that is refused; problem then says which key and what it takes, such as
// L".fields[0].type takes ...".
std::optional<PluginSettings> parsePluginSettings(const winrt::Windows::Data::Json::JsonObject& object,
    std::wstring* problem=nullptr);
std::optional<PluginValue> readPluginValue(const PluginField& field,std::wstring_view text);
// A choice as the settings show it, and the value that a shown one stands for. What is neither is given back.
std::wstring pluginChoiceShown(const PluginField& field,std::wstring_view choice);
std::wstring pluginChoiceWritten(const PluginField& field,std::wstring_view shown);

struct PluginValues {
    std::vector<PluginValue> values;
    bool recovered{};
};
PluginValues loadPluginValues(const fs::path& profile,const PluginManifest& manifest);
bool savePluginValues(const fs::path& profile,const PluginManifest& manifest,const std::vector<PluginValue>& values);
winrt::Windows::Data::Json::JsonObject pluginValuesEvent(const PluginManifest& manifest,const PluginValues& values);
// The same shape for any settings definition. A value that is missing or does not fit is its default.
winrt::Windows::Data::Json::JsonObject pluginSettingsData(const PluginSettings& definition,
    const std::vector<PluginValue>& values);
// The values of an object like the "values" member above, one for each field; a missing or unfit one is its default.
std::vector<PluginValue> pluginValuesFrom(const PluginSettings& definition,
    const winrt::Windows::Data::Json::JsonObject& values);

// Approval is tied to the bytes of the entry program. While this object lives, nobody can write, rename
// or delete that file, so the program that was hashed is the one that gets started. This notices a changed
// file; it is no barrier against a program that already runs with the user's rights.
class PluginEntryFile {
public:
    explicit PluginEntryFile(const fs::path& entry);
    ~PluginEntryFile();
    PluginEntryFile(const PluginEntryFile&)=delete;
    PluginEntryFile& operator=(const PluginEntryFile&)=delete;
    const std::wstring& sha256() const { return sha256_; } // Empty if the file could not be read.
private:
    HANDLE file_{INVALID_HANDLE_VALUE};
    std::wstring sha256_;
};
bool pluginApproved(const fs::path& profile,const PluginManifest& manifest,std::wstring_view sha256);
bool approvePlugin(const fs::path& profile,const PluginManifest& manifest,std::wstring_view sha256);
// Forgets the approval of an id, so that its plugin runs only after the user turns it on again. True when
// no approval is left.
bool revokePluginApproval(const fs::path& profile,std::wstring_view id);

struct PluginTheme {
    bool light{},highContrast{};
    COLORREF accent{};
    bool operator==(const PluginTheme&) const=default;
};
winrt::Windows::Data::Json::JsonObject pluginThemeEvent(const PluginTheme& theme);

// What events:media receives. The text is the user's own; it is kept out of status() and logs.
struct PluginMedia {
    bool playing{};
    std::wstring title,artist; // An empty title means that nothing is playing.
    bool operator==(const PluginMedia&) const=default;
};
winrt::Windows::Data::Json::JsonObject pluginMediaEvent(const PluginMedia& media);
// What events:window receives: the file name of the program in front, empty when it cannot be read. A folder
// in front of the name is dropped.
winrt::Windows::Data::Json::JsonObject pluginForegroundEvent(std::wstring_view app);
// What events:power receives.
struct PluginPower {
    std::wstring source;   // L"ac", L"battery" or L"unknown".
    int percent{-1};       // Of the battery; -1 where there is none or it cannot be read.
    uint64_t resumes{};    // Returns from sleep since Luardex started, so that one is never missed.
    bool operator==(const PluginPower&) const=default;
};
winrt::Windows::Data::Json::JsonObject pluginPowerEvent(const PluginPower& power);
// What events:display receives: how many screens, and the size and scale of the primary one.
struct PluginDisplay {
    int count{},width{},height{},scale{}; // Pixels and percent.
    bool operator==(const PluginDisplay&) const=default;
};
winrt::Windows::Data::Json::JsonObject pluginDisplayEvent(const PluginDisplay& display);
// What events:network receives. Nothing that names the network, the adapter or an address.
struct PluginNetwork {
    std::wstring connectivity; // L"none", L"local", L"constrained", L"internet" or L"unknown".
    bool metered{};
    bool operator==(const PluginNetwork&) const=default;
};
winrt::Windows::Data::Json::JsonObject pluginNetworkEvent(const PluginNetwork& network);
// What events:apps receives: the file names of the programs that have a window, sorted, each once, at most
// pluginAppMax. Folders are dropped.
inline constexpr size_t pluginAppMax=64;
std::vector<std::wstring> pluginAppNames(std::vector<std::wstring> paths);
winrt::Windows::Data::Json::JsonObject pluginAppsEvent(const std::vector<std::wstring>& names);
// What events:weather receives: the forecast the application holds for itself, never one fetched for a plugin.
// The name of the place tells roughly where the user is; the application writes it to no log.
struct PluginWeatherDay {
    std::wstring date; // YYYY-MM-DD, at the place.
    std::optional<int> high,low,code;
    bool operator==(const PluginWeatherDay&) const=default;
};
struct PluginWeatherHour {
    std::wstring time; // HH:MM, at the place.
    std::optional<int> temperature,code;
    bool operator==(const PluginWeatherHour&) const=default;
};
struct PluginWeather {
    bool available{};       // Without a forecast, only the availability and optional failure reason are sent.
    bool stale{};           // The last request failed; these are the values from before it.
    std::wstring city;      // As the application shows it.
    std::wstring updated;   // YYYY-MM-DD HH:MM of the reading, at the place.
    long long fetched{};    // When it was received, in seconds since 1970 (UTC).
    std::optional<int> temperature,code; // Celsius, and the WMO weather code.
    std::vector<PluginWeatherDay> days;   // At most 7, today first.
    std::vector<PluginWeatherHour> hours; // At most 8, the hours to come.
    bool notFound{};        // No matching location. No name or coordinates are sent in this case.
    bool operator==(const PluginWeather&) const=default;
};
struct Forecast;
// Numbers no place has and texts of another form are left out.
PluginWeather pluginWeather(bool inUse,const Forecast& forecast);
winrt::Windows::Data::Json::JsonObject pluginWeatherEvent(const PluginWeather& weather);
}
