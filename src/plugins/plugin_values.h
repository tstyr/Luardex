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
    bool operator==(const PluginField&) const=default;
};
struct PluginSettings {
    int version{};
    std::vector<PluginField> fields;
    bool operator==(const PluginSettings&) const=default;
};
inline constexpr size_t pluginFieldLimit=8;
std::optional<PluginSettings> parsePluginSettings(const winrt::Windows::Data::Json::JsonObject& object);
std::optional<PluginValue> readPluginValue(const PluginField& field,std::wstring_view text);

struct PluginValues {
    std::vector<PluginValue> values;
    bool recovered{};
};
PluginValues loadPluginValues(const fs::path& profile,const PluginManifest& manifest);
bool savePluginValues(const fs::path& profile,const PluginManifest& manifest,const std::vector<PluginValue>& values);
winrt::Windows::Data::Json::JsonObject pluginValuesEvent(const PluginManifest& manifest,const PluginValues& values);

bool pluginApproved(const fs::path& profile,const PluginManifest& manifest);
bool approvePlugin(const fs::path& profile,const PluginManifest& manifest);

struct PluginTheme {
    bool light{},highContrast{};
    COLORREF accent{};
    bool operator==(const PluginTheme&) const=default;
};
winrt::Windows::Data::Json::JsonObject pluginThemeEvent(const PluginTheme& theme);
}
