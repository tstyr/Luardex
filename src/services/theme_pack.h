#pragma once
// A look that can be handed to someone else: a small JSON file (.luardex-theme) with settings of the appearance,
// and nothing of the person or the PC it comes from. What goes in is named one by one in exportThemePack(); a
// path, a list of files or apps, a place, a display or a plugin is never among it, and what a file brings beyond
// these names is not read. Only the standard library is used here and in theme_pack.cpp, so the portable tests
// read and write the same files as the app.
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dx {
struct Config;

inline constexpr int themePackVersion = 1;
inline constexpr std::size_t themePackMostBytes = 64 * 1024; // Of the file. A larger one is not read.
// In characters, as the file has them.
inline constexpr std::size_t themeNameMost = 64, themeAuthorMost = 64, themeDescriptionMost = 240, themeFaceMost = 64;
// The accents by the names that the appearance page gives them, in the order of the tint setting.
inline constexpr std::array<std::wstring_view, 4> themeTintNames{L"ミント", L"青磁", L"アンバー", L"アイリス"};

// What the one who made the pack says about it. Shown before it is applied, and nothing else is done with it.
struct ThemePackInfo {
    std::wstring name, author, description;
    bool operator==(const ThemePackInfo&) const = default;
};
// Each setting is there only when the file has it, with a value of the right kind. The numbers are within the
// ranges of the file format, which are wider than what one version uses (usableThemePack()).
struct ThemePack {
    ThemePackInfo info;
    std::optional<bool> light, glass, wallAccent, ambientMedia, dockAlways, dockIndicator;
    std::optional<int> tint;            // 0..3, the accent of the settings page.
    std::optional<int> corner;          // 0..32 DIP.
    std::optional<int> spacing;         // 4..24 DIP.
    std::optional<int> surfaceOpacity;  // 50..100 %.
    std::optional<int> uiScale;         // 75..200 %.
    std::optional<int> widgetOpacity;   // 35..100 %, of the widgets of plugins.
    std::optional<std::wstring> face;
    std::optional<std::wstring> widgetLook; // Of the built-in widgets, a name of widgetStyleNames.
    std::optional<std::vector<int>> modules; // The items of the top bar in their order, each once.
    bool operator==(const ThemePack&) const = default;
};

enum class ThemePackError {
    none,
    tooLarge,   // More than themePackMostBytes.
    malformed,  // Not one JSON object, or not UTF-8.
    version,    // No themePackVersion, or one that this version does not read.
    text,       // A text that is too long, or has a character that is not for showing.
};
// The file as bytes, with or without a byte order mark. A setting of another kind is left out, as one that
// this version does not know; the pack is refused as a whole for the reasons above.
std::optional<ThemePack> parseThemePack(std::string_view json, ThemePackError* why = nullptr);
// As UTF-8, with the keys always in the same order. Texts that parseThemePack() would refuse are left out.
std::string serializeThemePack(const ThemePack& pack);

// The look of these settings. The texts are cut to their lengths and lose what is not for showing.
ThemePack exportThemePack(const Config& cfg, const ThemePackInfo& info);
// The pack as this version uses it: the numbers within the ranges of the settings, the face no longer than a
// setting keeps, a look that the widgets know, and the clock and the control centre among the items of the bar.
ThemePack usableThemePack(const ThemePack& pack);
// Whether nothing of it can be used here, so that applying it would change nothing.
bool themePackEmpty(const ThemePack& pack);

// What the settings that a pack changed were before.
struct ThemePackUndo {
    ThemePack before;                 // Only what the pack has; the look of the widgets is below.
    std::optional<bool> systemTheme;  // A pack that says light or dark ends following Windows.
    std::vector<std::pair<std::wstring, std::wstring>> widgetStyles; // The id of each built-in widget and its style.
    bool operator==(const ThemePackUndo&) const = default;
};
// Changes the settings that the pack has and no other.
ThemePackUndo applyThemePack(Config& cfg, const ThemePack& pack);
// Puts those back. Whatever else was changed since stays.
void revertThemePack(Config& cfg, const ThemePackUndo& undo);

// What applying the pack would change, in Japanese, for the question before it is applied: who it is from and
// each setting with the value it would get here.
std::wstring describeThemePack(const ThemePack& pack);
}
