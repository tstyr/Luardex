#pragma once
// What the controls of the control centre overview show. App draws them from these alone, so that the
// component window of the debug menu shows any state of them without the panel.
#include "app/app_ids.h"
#include "core/common.h"
#include "graphics/design.h"

namespace dx {
struct ControlBox { int x{},y{},w{},h{}; }; // DIPs.
// The translucent surfaces of the overview, from the palest one up.
enum class ControlVeil { hover, group, track, circle };

struct ControlTile {
    enum class Kind { connection, action, settings, mute };
    Kind kind{};
    ui::Glyph glyph{};
    std::wstring caption,status; // A connection shows both and an action its caption.
    bool active{}; // Connected, or muted.
    bool focused{},disabled{};
};
SIZE controlTileSize(ControlTile::Kind kind); // DIPs.

struct ControlLevel {
    bool volume{}; // Otherwise the brightness.
    int value{}; // Percent.
    bool muted{},focused{},disabled{};
};
inline constexpr int controlLevelHeight=40; // DIPs.
// The value at x: the ends of the range are half a height inside the level.
inline int controlLevelAt(const RECT& area,int x) {
    const int h=height(area);
    return std::clamp(MulDiv(x-h/2,100,std::max(1,static_cast<int>(width(area))-h)),0,100);
}

struct ControlAction { int id; ui::Glyph glyph; const wchar_t* name; const wchar_t* caption; };
inline constexpr std::array<ControlAction,5> controlActions{{
    {controlFocus,ui::Glyph::moon,L"集中モードの設定",L"集中"},
    {controlDisplay,ui::Glyph::monitor,L"ディスプレイの設定",L"画面"},
    {controlWallpaper,ui::Glyph::wallpaper,L"壁紙",L"壁紙"},
    {9,ui::Glyph::sound,L"オーディオ出力",L"出力"},
    {17,ui::Glyph::controls,L"アプリ別音量",L"アプリ音量"}}};
} // namespace dx
