#pragma once

#include "app/tool/settings_layout.h"
#include "app/ui_text.h"
#include "core/common.h"
#include "graphics/design.h"

#include <array>

namespace dx {

inline constexpr wchar_t settingChoice[] = L"DesktopExtension.SettingChoice";
inline constexpr wchar_t settingPill[] = L"DesktopExtension.SettingPill"; // One of several choices that stand as pills.
inline constexpr int appearanceScaleChoice=47,appearanceAccentChoice=51,appearanceFontChoice=52;
inline constexpr std::array accentChoices{L"ミント",L"青磁",L"アンバー",L"アイリス"};
// How a yes or no of a plugin's own settings is shown: off, then on.
inline constexpr std::array switchChoices{L"オフ",L"オン"};
// Read back from the button in either language.
inline bool switchChosen(std::wstring_view shown) { return shown==switchChoices[1]||shown==uiEnglish(switchChoices[1]); }
inline constexpr std::array scaleChoices{80,90,100,110,120,130};
inline constexpr std::array fontChoices{L"Segoe UI",L"Yu Gothic UI",L"Meiryo UI",ui::robotoNoto.name};

struct SettingOption {
    std::wstring label;
    int value{};
    std::wstring data;
};

// The row of the font choices that lists the installed faces instead of naming one.
inline constexpr int loadFontsOption=-1;
inline constexpr wchar_t loadFontsLabel[]=L"読み込む…";

// The faces as options with the saved one selected; a saved face that is not among them stays at the
// end. With offerLoad the load row follows, so it is never the selected one.
inline std::vector<SettingOption> fontOptions(std::wstring_view saved,std::vector<std::wstring> faces,
    bool offerLoad,int& selected) {
    std::vector<SettingOption> options;
    options.reserve(faces.size()+2);
    for(auto& face:faces)options.push_back({std::move(face)});
    const auto current=std::find_if(options.begin(),options.end(),[&](const auto& option){return option.label==saved;});
    selected=static_cast<int>(current-options.begin());
    if(current==options.end())options.push_back({std::wstring(saved)});
    if(offerLoad)options.push_back({loadFontsLabel,loadFontsOption});
    return options;
}

struct SettingsChoicePopup {
    HWND window{},list{},anchor{};
    std::vector<SettingOption> options;
    ui::SettingsChoicePlacement placement;
    RECT viewportClip{};
    int selected{-1},hovered{-1};
    ULONGLONG started{};
};

// Every field has this width, so that they line up. The name of a pair of faces fits it, also beside the
// scroll bar of the full list.
inline constexpr int settingFieldWidth=188;

}
