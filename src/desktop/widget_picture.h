#pragma once
#include "core/common.h"
#include "desktop/widget_content.h"
#include "graphics/dib_canvas.h"
#include <memory>
#include <optional>

namespace dx {
// The colours of a high-contrast scheme of Windows: what is written on what, and what is filled.
struct WidgetContrast {
    COLORREF text{},base{},fill{},onFill{};
    bool operator==(const WidgetContrast&) const=default;
};
struct WidgetStyle {
    BuiltInWidget kind{};
    UINT dpi{96};
    WidgetLook look{};
    std::wstring face; // As the fonts of the shell are named; empty is Segoe UI.
    WidgetSize size{};
    COLORREF accent{}; // Only for the look that has it.
    std::optional<WidgetContrast> contrast{}; // While such a scheme is on: every look is then a card in its colours.
    bool operator==(const WidgetStyle&) const=default;
};
// What a widget is drawn in. Those from text to saturday are for words, each of which can be read on all of the card.
enum class WidgetInk : size_t {
    text,quiet,accent,sunday,saturday,onPill, // onPill lies on pill.
    pill,cloud,moon,sun,water,first,second,cool,warm,track,count
};
struct WidgetInks {
    COLORREF top{},bottom{},border{},light{}; // The card: from the top to the bottom, its edge and the light within that.
    std::array<COLORREF,static_cast<size_t>(WidgetInk::count)> ink{};
    COLORREF of(WidgetInk which) const { return ink[static_cast<size_t>(which)]; }
};
// Interactive transport buttons of the media widget, in DIP inside the widget, shared between painting and hit-testing.
struct MediaWidgetButton {
    int command{}; // 1: play/pause, 2: previous, 3: next (matches Services::transport).
    RECT area{};
    bool primary{};
};
std::vector<MediaWidgetButton> mediaWidgetButtons(WidgetSize size,bool active,bool cover=false);
// Those of a card. The look without one is drawn with the inks of the dark one.
WidgetInks widgetInks(const WidgetStyle& style,const WidgetContent& content);
// The whole widget, finished in memory: premultiplied pixels with smooth edges, clear where the desktop shows.
// Null when Windows has no memory for it.
std::unique_ptr<ui::DibCanvas> drawWidget(const WidgetStyle& style,SIZE size,const WidgetContent& content);
}
