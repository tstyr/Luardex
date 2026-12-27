#pragma once
#include <functional>
#include <map>
#include "plugins/plugin_protocol.h"

// A view a plugin describes and the host draws: the tree, its checks and where each part goes. Nothing here
// draws or owns a window, so the same result serves any surface the app shows a plugin on.
namespace dx {
enum class ViewType {
    column,row,group,card,            // Hold other parts.
    text,label,number,icon,badge,separator,spacer,progress,image,grid,chart,
    button,toggle,slider,list,field   // Take input.
};
enum class ViewStyle { body,strong,title };
enum class ViewTone { neutral,accent,warning,danger };

struct ViewEntry {                    // One row of a list.
    std::wstring id,title,detail;
    wchar_t glyph{};
    bool operator==(const ViewEntry&) const=default;
};
struct ViewCell {                     // One cell of a grid.
    std::wstring text;                // May be empty.
    ViewTone tone{ViewTone::neutral};
    bool strong{};
    bool operator==(const ViewCell&) const=default;
};
struct ViewNode {
    ViewType type{ViewType::column};
    std::wstring id;                  // Parts that take input.
    std::wstring text;                // Text, caption or title; the unit of a number.
    wchar_t glyph{};                  // icon and, optionally, button.
    // image: value is its side; chart: its height; grid: the height of a row, 0 for the usual one. All in DIP.
    double value{},minimum{},maximum{1},step{};
    bool on{},disabled{};
    ViewStyle style{ViewStyle::body};
    ViewTone tone{ViewTone::neutral};
    std::optional<COLORREF> color;
    std::wstring selected;            // list: the id of the chosen row, or empty.
    std::vector<ViewEntry> entries;
    std::vector<ViewNode> children;
    std::wstring typed,hint;          // field: what it holds, and what it shows while that is empty.
    bool live{};                      // field: the text is sent while it is typed, too.
    bool valueShown{true};            // slider: its value is written beside the label.
    int columns{};
    std::vector<ViewCell> cells;
    std::vector<double> points;       // chart: from 0 to 1, the oldest first.
    bool operator==(const ViewNode&) const=default;
};

bool viewContainer(ViewType type);
bool viewInteractive(ViewType type);

// Reads {"view": node} from a render result. One wrong part refuses the whole view, as with topbar items,
// so that a mistake is not half drawn. Keys this build does not know are skipped.
std::optional<ViewNode> parsePluginView(const winrt::Windows::Data::Json::JsonObject& result,std::wstring& error);

// The "preview" of a manifest: a picture of the plugin, drawn before it has ever run. It is a view like any other,
// held to tighter limits, and nothing in it acts. No image: what one shows is what the user is playing.
inline constexpr size_t pluginPreviewUnits=4096; // Of its JSON text.
inline constexpr size_t pluginPreviewParts=24;
std::optional<ViewNode> parsePluginPreview(std::wstring_view json,std::wstring& error);

// Sizes in the pixels of the surface.
struct ViewMetrics {
    int dpi{96};                      // Scales the sizes a plugin gives in DIP.
    int gap{8},cardPadding{12},caption{18},control{32},slider{32},progress{6},separator{1},listRow{36};
    int listRows{6};                  // A longer list scrolls inside its own box.
    // Natural size of a text, label, number, icon, badge, button or toggle, at most `width` wide.
    std::function<SIZE(const ViewNode& node,int width)> measure;
    int cell{24};                     // Height of a row of a grid.
    int listMore{};                   // Below a list with rows left out, the line that says how many; 0: none.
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

// What the user has typed in a field and not entered yet, by the id of the field. given is what the plugin had last
// put there.
struct ViewDraft { std::wstring text,given; };
using ViewDrafts=std::map<std::wstring,ViewDraft>;
void typeInField(ViewNode& field,ViewDrafts& drafts,std::wstring text); // The user changed what it holds.
// Puts the drafts into a view that the plugin has just drawn, so that a redraw does not take away what is being
// typed. A draft ends when its field is gone, or when the plugin puts another value there than before, as to clear
// it or to offer something to edit; not while the user is typing in it, which typing names.
void keepViewDrafts(ViewNode& root,ViewDrafts& drafts,std::wstring_view typing);
// The same for a view that takes the place of the one shown. False when both look alike. The drafts have then still
// learned what the plugin put there, which may be the very text that was typed.
bool refreshView(const ViewNode& shown,ViewNode& next,ViewDrafts& drafts,std::wstring_view typing);

// The room for the parts of a widget whose place is this large, both in DIP.
inline constexpr int widgetPadding=14;
struct WidgetRoom {
    int width{},height{};
    bool operator==(const WidgetRoom&) const=default;
};
constexpr WidgetRoom widgetPartsRoom(int width,int height) {
    return {std::max(0,width-2*widgetPadding),std::max(0,height-2*widgetPadding)};
}

// A slider offers its minimum, every whole step from it and its maximum.
int viewSliderCount(const ViewNode& slider);                  // The last position.
int viewSliderPosition(const ViewNode& slider);               // The position nearest the value.
double viewSliderValue(const ViewNode& slider,int position);  // The value a position stands for.
}
