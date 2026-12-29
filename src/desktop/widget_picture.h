#pragma once
#include "core/common.h"
#include "desktop/widget_content.h"
#include "graphics/dib_canvas.h"
#include <memory>

namespace dx {
struct WidgetStyle {
    BuiltInWidget kind{};
    UINT dpi{96};
    WidgetLook look{};
    std::wstring face; // As the fonts of the shell are named; empty is Segoe UI.
    WidgetSize size{};
    COLORREF accent{}; // Only for the look that has it.
    bool operator==(const WidgetStyle&) const=default;
};
// The whole widget, finished in memory: premultiplied pixels with smooth edges, clear where the desktop shows.
// Null when Windows has no memory for it.
std::unique_ptr<ui::DibCanvas> drawWidget(const WidgetStyle& style,SIZE size,const WidgetContent& content);
}
