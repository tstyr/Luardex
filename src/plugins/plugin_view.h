#pragma once
#include <functional>
#include "plugins/plugin_protocol.h"

// A view a plugin describes and the host draws: the tree, its checks and where each part goes. Nothing here
// draws or owns a window, so the same result serves any surface the app shows a plugin on.
namespace dx {
enum class ViewType {
    column,row,group,card,            // Hold other parts.
    text,label,number,icon,badge,separator,spacer,progress,
    button,toggle,slider,list         // Take input.
};
enum class ViewStyle { body,strong,title };
enum class ViewTone { neutral,accent,warning,danger };

struct ViewEntry {                    // One row of a list.
    std::wstring id,title,detail;
    wchar_t glyph{};
    bool operator==(const ViewEntry&) const=default;
};
struct ViewNode {
    ViewType type{ViewType::column};
    std::wstring id;                  // Parts that take input.
    std::wstring text;                // Text, caption or title; the unit of a number.
    wchar_t glyph{};                  // icon and, optionally, button.
    double value{},minimum{},maximum{1},step{};
    bool on{},disabled{};
    ViewStyle style{ViewStyle::body};
    ViewTone tone{ViewTone::neutral};
    std::optional<COLORREF> color;
    std::wstring selected;            // list: the id of the chosen row, or empty.
    std::vector<ViewEntry> entries;
    std::vector<ViewNode> children;
    bool operator==(const ViewNode&) const=default;
};

bool viewContainer(ViewType type);
bool viewInteractive(ViewType type);

// Reads {"view": node} from a render result. One wrong part refuses the whole view, as with topbar items,
// so that a mistake is not half drawn. Keys this build does not know are skipped.
std::optional<ViewNode> parsePluginView(const winrt::Windows::Data::Json::JsonObject& result,std::wstring& error);

// Sizes in the pixels of the surface.
struct ViewMetrics {
    int dpi{96};                      // Scales the sizes a plugin gives in DIP.
    int gap{8},cardPadding{12},caption{18},control{32},slider{32},progress{6},separator{1},listRow{36};
    int listRows{6};                  // A longer list scrolls inside its own box.
    // Natural size of a text, label, number, icon, badge, button or toggle, at most `width` wide.
    std::function<SIZE(const ViewNode& node,int width)> measure;
};
struct ViewPlacement {
    const ViewNode* node{};           // Points into the tree that was laid out.
    RECT box{};
};
struct ViewLayout {
    std::vector<ViewPlacement> parts; // A container comes before what it holds, so drawing in order works.
    int height{};
};
ViewLayout layoutPluginView(const ViewNode& root,int width,const ViewMetrics& metrics);
// The part with this id that takes input, or null.
const ViewNode* viewPart(const ViewNode& root,std::wstring_view id);
// The part under the point that takes input and is not disabled, or null.
const ViewPlacement* viewHit(const ViewLayout& layout,POINT point);

// A slider offers its minimum, every whole step from it and its maximum.
int viewSliderCount(const ViewNode& slider);                  // The last position.
int viewSliderPosition(const ViewNode& slider);               // The position nearest the value.
double viewSliderValue(const ViewNode& slider,int position);  // The value a position stands for.
}
