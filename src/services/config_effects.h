#pragma once
#include "services/config.h"

namespace dx {
// What the running app still has to do after Import or Reset replaced the whole configuration.
struct ConfigEffects {
    bool history{};       // persistent history turned on or off
    bool eraseHistory{};  // turned off, which deletes the saved file: confirm first
    bool notifications{}; // notification access turned on or off
    bool display{};       // fonts and layout follow the scale and face
    bool reserve{};       // top work-area reservation
    bool hideTaskbar{};   // taskbar hiding newly turned on
    bool clocks{};        // additional Windows clocks
    bool dockSpace{};     // work area held for the Dock and released from the hidden taskbar
    bool plugins{};       // the set of plugins to run, or what they are given
};
ConfigEffects configEffects(const Config& before, const Config& after);
// Safe mode has no Services to delete the saved history, so it keeps on what the stored settings have on.
void keepSavedHistory(const Config& stored, Config& next);
// Neither an import nor a reset hands a plugin information that the user had stopped.
void keepPluginStops(const Config& current, Config& next);
// An imported file must not turn programs on: the plugins and their desktop widgets stay as on this PC.
void keepPluginChoice(const Config& current, Config& imported);
}
