#pragma once
// What the files of the settings window share: how a text of a page is set, and how its controls are marked.
#include "core/common.h"

namespace dx {
inline constexpr int settingsScrollRail = 14;
// How a piece of text on a page is set: in a row, as an explanation, as the name of a group, or as
// what a name stands at. In the store also as the name of what can be got, as a mark, and as its tile.
enum class SettingsText {body,note,heading,value,title,badge,tile};
inline constexpr wchar_t settingText[] = L"DesktopExtension.SettingText";
inline constexpr wchar_t settingTile[] = L"DesktopExtension.SettingTile"; // On a tile: its place in storeTiles, from 1.
inline constexpr wchar_t settingPrimary[] = L"DesktopExtension.SettingPrimary"; // On a button: what the card is there for.
inline SettingsText textStyle(HWND control) {
    const auto stored=reinterpret_cast<INT_PTR>(GetPropW(control,settingText));
    return stored?static_cast<SettingsText>(stored-1):SettingsText::body;
}
} // namespace dx
