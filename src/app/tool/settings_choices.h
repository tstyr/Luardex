#pragma once

#include "core/common.h"

#include <array>

namespace dx {

inline constexpr wchar_t settingChoice[] = L"DesktopExtension.SettingChoice";
inline constexpr std::array accentChoices{L"ミント",L"青磁",L"アンバー",L"アイリス"};
inline constexpr std::array scaleChoices{80,90,100,110,120,130};
inline constexpr std::array fontChoices{L"Segoe UI",L"Yu Gothic UI",L"Meiryo UI"};

inline RECT settingFieldFace(RECT bounds,int maximumWidth,int inset) {
    return {std::max(bounds.left+2,bounds.right-maximumWidth),bounds.top+inset,
        bounds.right-inset,bounds.bottom-inset};
}

}
