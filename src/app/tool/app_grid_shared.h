#pragma once
// What several of the files of the launcher's list need: the names of its orders, filters and sections.
#include "app/tool/launcher_layout.h"
#include "core/common.h"
#include "services/app_catalog.h"
#include <array>
#include <string_view>

namespace dx {
inline constexpr std::array sectionNames{L"お気に入り", L"よく使うアプリ", L"最近使ったアプリ", L"すべてのアプリ"};
inline constexpr std::array filters{L"すべて", L"フォルダ", L"お気に入り", L"最近使用"};
inline constexpr const auto& orders=launcher::orderNames;

inline bool sameTarget(const AppItem& item,std::wstring_view target) { return equal(item.target,target); }
}
