#pragma once
// Fixed sizes of the bar and its panels, and the names and signs of the pages and the modules.
#include "app/app_types.h"
#include "app/tool/settings_layout.h"
#include "core/common.h"
#include "graphics/design.h"
#include <array>
#include <tuple>
#include <type_traits>

namespace dx {
inline constexpr int tooltipHeight=29;
inline constexpr int mediaTimelineTop=156;
// Every module with text puts its icon in the same slot and starts the text at the same place.
inline constexpr int barIconSlot=7,barIconSlotSize=20,barGlyph=18,barTextInset=33;
inline constexpr int mediaTitleLeftInset=barTextInset,mediaTitleRightInset=32;
inline constexpr int galleryPageSize=6;
inline constexpr int gridMaxItems=40;
inline constexpr std::array modulePanels{Panel::closed,Panel::closed,Panel::media,Panel::closed,Panel::calendar,
    Panel::notice,Panel::control,Panel::closed,Panel::weather};
inline constexpr int weatherPanelInset=ui::panelInset,weatherPanelHeight=471,weatherFooterOffset=38;
// New pages go at the end: the others are referred to by number.
// The debug page stays last: it is listed only while the debug menu is unlocked (App::settingsPageCount).
inline const std::array<const wchar_t*,17> pages{L"一般", L"外観", L"トップバー", L"Dock", L"壁紙", L"ウィジェット", L"メディア",L"通知",L"天気",L"監視",L"ショートカット",L"パフォーマンス",L"互換性・復旧",L"情報",L"プラグイン",L"ランチャー",L"デバッグ"};
inline constexpr int mediaPage=6, weatherPage=8, aboutPage=13, pluginsPage=14, launcherPage=15, debugPage=16;
inline const std::array<const wchar_t*,9> modules{L"検索",L"タスクビュー",L"メディア",L"CPU / RAM",L"時計",L"通知",L"操作",L"",L"天気"};
using ui::Glyph;
using Palette=ui::Theme;
inline constexpr std::array<Glyph,9> moduleGlyphs{Glyph::search,Glyph::workspaces,Glyph::music,Glyph::chart,Glyph::clock,
    Glyph::bell,Glyph::controls,Glyph::wallpaper,Glyph::cloud};
inline constexpr std::array<Glyph,17> pageGlyphs{Glyph::settings,Glyph::palette,Glyph::controls,Glyph::dock,Glyph::wallpaper,
    Glyph::widgets,Glyph::music,Glyph::bell,Glyph::cloud,Glyph::chart,Glyph::keyboard,Glyph::brightness,Glyph::shield,Glyph::info,
    Glyph::plus,Glyph::grid,Glyph::bug};
static_assert(std::tuple_size_v<decltype(pages)> ==std::tuple_size_v<decltype(pageGlyphs)>);
static_assert(ui::settingsNavOrder.size()==std::tuple_size_v<std::remove_cvref_t<decltype(pageGlyphs)>>,
    "every settings page has a place in the sidebar");
} // namespace dx
