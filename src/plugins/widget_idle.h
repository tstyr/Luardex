#pragma once
#include "plugins/plugin_manager.h"
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// When a widget is not asked for, or less often. Apart from any window, so that it can be tested.
namespace dx {
// The requests of the widgets that can be seen. One that is left out is drawn from nothing when it comes back and
// counts its inputs from zero again, so the numbers kept for it are dropped. With them kept, the first view after
// its return would be taken for one from before the last input and never be shown.
template<class Request,class Widgets>
std::vector<Request> askedWidgets(Widgets& widgets) {
    std::vector<Request> asked;
    for(auto& widget:widgets){
        if(widget->hidden){widget->sent=widget->reflected=0;continue;}
        if(widget->request.plugin.empty())continue; // Never given a declaration.
        asked.push_back(widget->request);
    }
    return asked;
}
// What a placed widget is asked for, in the room it has. declared holds the saved settings as its declaration reads
// them, and is empty while no declaration can be read: what was asked before is then kept, in the room there is now,
// as defaults would be drawn in place of the saved settings otherwise. One that never had a declaration keeps an
// empty request, which askedWidgets leaves out.
inline void placeRequest(PluginWidgetRequest& request,const std::wstring& plugin,const std::wstring& widget,
    std::optional<std::vector<PluginValue>> declared,WidgetRoom room,const std::wstring& style={}) {
    if(declared)request={plugin,widget,std::move(*declared),room,style};
    else if(!request.plugin.empty())request.room=room;
}
// Whether the plugin's manifest has been found since before, so that it is to be read again for a widget placed
// without its declaration: the plugin has another process or another state now, one it takes a manifest to reach.
// Not while it is starting, when it has not been looked for yet.
inline bool pluginFoundSince(const std::vector<PluginStatus>& before,const std::vector<PluginStatus>& now,
    std::wstring_view id) {
    for(const auto& status:now){
        if(status.id!=id)continue;
        if(status.state==PluginState::starting||status.hold==PluginHold::missing||status.hold==PluginHold::tooMany)
            return false;
        return std::none_of(before.begin(),before.end(),[&](const PluginStatus& old){
            return old.id==id&&old.state==status.state&&old.generation==status.generation;
        });
    }
    return false;
}
// Whether a widget is to be left out. All of them while the desktop cannot be shown. Otherwise, unless the settings
// say not to, the one a window hides: not while they are arranged, which puts them above every window, nor the one
// being typed into.
constexpr bool widgetHidden(bool pauses,bool desktopCovered,bool arranging,bool typedInto,bool behindWindow) {
    return desktopCovered||(pauses&&behindWindow&&!arranging&&!typedInto);
}
// Notes what was found out about a widget, in its hidden and coveredBy (which counts only while it is hidden).
// behind is the window it is left out for, or null where the desktop as a whole cannot be shown or it is seen.
// changed: it is now to be asked for, or no longer. named: that window has not been why until now, so it is to be
// named. That is also so where the widget was left out already: the desktop could not be shown, or another window
// covered it, such as the one a list that is about to be read again still holds.
struct WidgetMark { bool changed{},named{}; };
template<class Widget>
WidgetMark markWidget(Widget& widget,bool hidden,HWND behind) {
    const WidgetMark mark{hidden!=widget.hidden,behind&&!(widget.hidden&&widget.coveredBy==behind)};
    widget.hidden=hidden;
    widget.coveredBy=behind;
    return mark;
}
// Whether Windows is saving power, from either of the settings it reports. The older one tells of the battery saver.
// The newer one, from Windows 11 24H2 on, tells of the energy saver that takes its place, which can also be on with
// mains power. Where the newer one does not exist it is never sent, and the older one counts as before.
struct PowerSaving {
    bool battery{},energy{};
    bool on() const { return battery||energy; }
    // False for a setting that is neither.
    bool note(const GUID& which,DWORD value) {
        if(IsEqualGUID(which,GUID_POWER_SAVING_STATUS))battery=value!=0;
        else if(IsEqualGUID(which,GUID_ENERGY_SAVER_STATUS))energy=value!=ENERGY_SAVER_OFF;
        else return false;
        return true;
    }
};
// Whether a view is to be taken over: not one drawn before the last input, which would undo on screen what the
// user did. answered and reflected are the input it, and the one on screen, were drawn after.
constexpr bool widgetViewDue(uint64_t answered,uint64_t sent,bool otherView,uint64_t reflected) {
    return answered>=sent&&(otherView||answered!=reflected);
}
// The least time between two drawings of a widget. While Windows saves battery it is the longer one, except for
// that long after the user did something with the widget: what follows from it would seem to be lost.
constexpr DWORD widgetRedrawMs(bool saving,ULONGLONG now,ULONGLONG used,DWORD normal,DWORD saved) {
    return saving&&!(used&&now-used<saved)?saved:normal;
}
// When a widget that asks to be drawn is due, seen at now. 0, at once, for one that was never drawn and for one that
// may be drawn before its turn: the host draws the art of a new track at once, so what the plugin writes beside it,
// its title above all, is not to trail it by the interval. soon is until when that is so, counted from the change of
// the track. Two turns at most are taken ahead, as a player may report a change in two steps. Never while Windows
// saves battery. What was taken ahead is given back a little at a time: the next drawing waits for its turn, but no
// longer than the spacing and half the usual one after drawn, when the widget was last drawn, so that what it shows
// does not stand still until the turns have caught up.
constexpr ULONGLONG widgetDue(bool saving,ULONGLONG now,ULONGLONG rendered,ULONGLONG drawn,ULONGLONG used,
    ULONGLONG soon,DWORD normal,DWORD saved) {
    if(!rendered||(!saving&&now<soon&&rendered<now+normal))return 0;
    const DWORD spacing=widgetRedrawMs(saving,now,used,normal,saved);
    return std::min(rendered+spacing,drawn+spacing+normal/2);
}
// The turn that a drawing made now takes. One made before its time takes the next one, which puts off what follows,
// so that over time a widget is drawn no more often.
constexpr ULONGLONG widgetTurn(ULONGLONG now,ULONGLONG rendered,DWORD spacing) {
    return rendered&&now<rendered+spacing?rendered+spacing:now;
}
}
