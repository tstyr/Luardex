#pragma once
#include "core/common.h"
#include "desktop/widget_stack.h"
#include "graphics/dib_canvas.h"
#include <memory>

namespace dx {
// What a built-in widget says: the clock has the time, the date and the seven days of the week, the others one text.
using WidgetLines=std::vector<std::wstring>;
struct WidgetStyle {
    BuiltInWidget kind{};
    UINT dpi{96};
    bool transparent{};
    std::wstring face; // As the fonts of the shell are named; empty is Segoe UI.
    bool operator==(const WidgetStyle&) const=default;
};
// The whole widget, finished in memory: premultiplied pixels with smooth edges, clear where the desktop shows.
// Null when Windows has no memory for it.
std::unique_ptr<ui::DibCanvas> drawWidget(const WidgetStyle& style,SIZE size,const WidgetLines& lines);
}
