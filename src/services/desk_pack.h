#pragma once
// A desk that can be handed to someone else (.luardex-desk): a theme pack (theme_pack.h) with one more part, which says
// which widgets stand where and of which plugins they are. As a theme pack it carries nothing of the person or the PC:
// no path, region, notification setting, display or value that a widget was given. A version that only knows themes can
// still read the look out of it. Implemented in theme_pack.cpp, beside the reader that both use.
#include "services/config.h"
#include "services/theme_pack.h"

namespace dx {
inline constexpr int deskPackVersion=1;
inline constexpr std::size_t deskIdMost=64; // Characters of the id of a plugin or of one of its widgets.

struct DeskPackWidget {
    std::optional<BuiltInWidget> kind; // Or one of a plugin:
    std::wstring plugin,widget;
    std::wstring style,size;      // Names; empty is the usual one. A plugin's has no size name but the numbers below.
    int opacity{94};
    bool automatic{};             // Only of a built-in one: it stands in the corner instead of at x, y.
    int corner{};
    int x{},y{},width{},height{}; // DIP from the top left of the work area of the main display.
    int stack{},stackOrder{};     // Those with the same number lie on top of each other; 0: on its own.
    bool stackActive{true};
    bool operator==(const DeskPackWidget&) const=default;
};
struct DeskPack {
    ThemePack look;
    std::vector<DeskPackWidget> widgets; // Only those that are shown.
    bool operator==(const DeskPack&) const=default;
};

// As the same functions for a theme. Without its part of the desk a file is refused as of another version: it is a theme.
std::optional<DeskPack> parseDeskPack(std::string_view json,ThemePackError* why=nullptr);
std::string serializeDeskPack(const DeskPack& pack);
DeskPack exportDeskPack(const Config& cfg,const ThemePackInfo& info);

// The plugins of the pack that are not in use here, each once. Nothing of them is installed, turned on or placed.
std::vector<std::wstring> missingDeskPlugins(const DeskPack& pack,const Config& cfg);
struct DeskPackUndo {
    ThemePackUndo look;
    std::vector<WidgetPlacement> widgets;
    std::vector<PluginWidgetPlacement> pluginWidgets;
};
// The widgets of the pack take the place of those that are shown now. A widget of a plugin that is already placed keeps
// its own settings, and one that the pack does not have is hidden.
DeskPackUndo applyDeskPack(Config& cfg,const DeskPack& pack);
// Puts the look and the widgets back. What a plugin's widget was given since stays with it.
void revertDeskPack(Config& cfg,const DeskPackUndo& undo);
std::wstring describeDeskPack(const DeskPack& pack,const Config& cfg);
} // namespace dx
