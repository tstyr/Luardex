#pragma once
#include <windows.h>
#include <cstdint>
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
        asked.push_back(widget->request);
    }
    return asked;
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
    bool note(const GUID& setting,DWORD value) {
        if(IsEqualGUID(setting,GUID_POWER_SAVING_STATUS))battery=value!=0;
        else if(IsEqualGUID(setting,GUID_ENERGY_SAVER_STATUS))energy=value!=ENERGY_SAVER_OFF;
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
}
