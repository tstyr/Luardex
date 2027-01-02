#pragma once
#include "core/common.h"
#include "desktop/widget_stack.h"
#include "desktop/widget_stack_group.h"

// The built-in widgets as the settings keep them: a list, in which each entry has an id of its own, so that there can
// be more than one of a kind.
namespace dx {
inline constexpr size_t builtInPlacementLimit=12;
inline constexpr std::array<std::wstring_view,widgetLookKinds> widgetStyleNames{L"card",L"light",L"accent",L"clear"};
inline constexpr std::array<std::wstring_view,builtInWidgetCount> builtInWidgetNames{L"clock",L"weather",L"stats",L"media"};

inline constexpr std::array<std::wstring_view,widgetSizeCount> widgetSizeNames{L"standard",L"small",L"medium",L"large"};
inline WidgetSize widgetSizeNamed(std::wstring_view name) {
    const auto found=std::find(widgetSizeNames.begin(),widgetSizeNames.end(),name);
    return found==widgetSizeNames.end()?WidgetSize::standard:static_cast<WidgetSize>(found-widgetSizeNames.begin());
}

inline WidgetLook widgetStyleNamed(std::wstring_view name) {
    const auto found=std::find(widgetStyleNames.begin(),widgetStyleNames.end(),name);
    return found==widgetStyleNames.end()?WidgetLook::card:static_cast<WidgetLook>(found-widgetStyleNames.begin());
}

struct WidgetPlacement {
    std::wstring id;                    // Stays with the widget for as long as it exists.
    BuiltInWidget kind{};
    bool shown{};
    std::wstring style{widgetStyleNames[0]}; // One that this version does not know is kept, and drawn as a card.
    std::wstring size{widgetSizeNames[0]}; // Likewise, and drawn in the standard size.
    int opacity{94};
    bool automatic{true};               // Stands with the others of its corner. Otherwise at the place below.
    int corner{widgetCornerRight};
    std::wstring monitor;               // Device path of the display; empty is the primary one.
    int x{},y{};                        // As those of a plugin's widget: DIP from the top left of the work area.
    std::wstring stackId{};             // Those with the same one lie on top of each other, also those of plugins.
    int stackOrder{};
    bool stackActive{true};             // It is the one in front (widget_stack_group.h).
    bool mediaLeftAlign{};              // Large media widget aligns text (and card artwork) left like compact.
    bool mediaShowAlbum{};              // Show album title alongside artist (hidden by default).
    bool mediaCover{};                  // Media widget uses full-bleed cover design with blurred bottom.
    WidgetLook look() const { return widgetStyleNamed(style); }
    void dress(WidgetLook to){ style=widgetStyleNames[static_cast<size_t>(to)]; }
    bool transparent() const { return look()==WidgetLook::clear; }
    void clear(bool on){ dress(on?WidgetLook::clear:WidgetLook::card); }
    WidgetSize sized() const { return widgetSizeNamed(size); }
    void resize(WidgetSize to){ size=widgetSizeNames[static_cast<size_t>(to)]; }
    void stand(int where){ automatic=true;corner=where;clearStack(*this); }
    bool operator==(const WidgetPlacement&) const=default;
};

inline std::wstring newWidgetId(const std::vector<WidgetPlacement>& taken,BuiltInWidget kind) {
    for(size_t number=1;;++number){
        const auto id=std::wstring(builtInWidgetNames[static_cast<size_t>(kind)])+L"-"+std::to_wstring(number);
        if(std::none_of(taken.begin(),taken.end(),[&](const auto& other){return other.id==id;}))return id;
    }
}
// The first of a kind, which the settings page changes. Added when there is none.
inline WidgetPlacement& firstWidget(std::vector<WidgetPlacement>& widgets,BuiltInWidget kind) {
    const auto found=std::find_if(widgets.begin(),widgets.end(),[&](const auto& each){return each.kind==kind;});
    if(found!=widgets.end())return *found;
    WidgetPlacement added;
    added.id=newWidgetId(widgets,kind);
    added.kind=kind;
    return widgets.emplace_back(std::move(added));
}
// All of a kind on or off, for the switch of the settings page. The first is added when there is none. One that is turned
// off leaves its stack: turned on again behind another one, it would seem to be missing.
inline void showWidgets(std::vector<WidgetPlacement>& widgets,BuiltInWidget kind,bool on) {
    firstWidget(widgets,kind);
    for(auto& each:widgets)if(each.kind==kind){
        each.shown=on;
        if(!on)clearStack(each);
    }
}
// Takes one off the desktop. The last of its kind keeps how it looked, for when it is wanted again.
inline void takeOffWidget(std::vector<WidgetPlacement>& widgets,const std::wstring& id) {
    const auto found=std::find_if(widgets.begin(),widgets.end(),[&](const auto& each){return each.id==id;});
    if(found==widgets.end())return;
    const auto kind=found->kind;
    if(std::count_if(widgets.begin(),widgets.end(),[&](const auto& each){return each.kind==kind;})>1)widgets.erase(found);
    else{found->shown=false;clearStack(*found);}
}
inline std::vector<WidgetPlacement> standardWidgets() {
    std::vector<WidgetPlacement> result;
    for(size_t kind=0;kind<builtInWidgetCount;++kind)firstWidget(result,static_cast<BuiltInWidget>(kind));
    return result;
}
}
