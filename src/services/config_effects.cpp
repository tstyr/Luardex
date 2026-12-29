#include "services/config_effects.h"

namespace dx {
ConfigEffects configEffects(const Config& before, const Config& after) {
    ConfigEffects effects;
    effects.history = before.persistNotices != after.persistNotices;
    effects.eraseHistory = before.persistNotices && !after.persistNotices;
    effects.notifications = before.notificationAccess != after.notificationAccess;
    effects.display = before.uiScale != after.uiScale || before.face != after.face || before.shellDisplay != after.shellDisplay;
    effects.reserve = before.reserveTop != after.reserveTop;
    effects.hideTaskbar = !before.hideTaskbar && after.hideTaskbar;
    effects.clocks = before.showAdditionalClocks != after.showAdditionalClocks;
    effects.dockSpace = before.dockWorkArea != after.dockWorkArea;
    effects.plugins = before.plugins != after.plugins || before.pluginStops != after.pluginStops;
    return effects;
}
void keepSavedHistory(const Config& stored, Config& next) {
    if (stored.persistNotices) next.persistNotices = true;
}
void keepPluginChoice(const Config& current, Config& imported) {
    imported.plugins = current.plugins;
    imported.pluginWidgets = current.pluginWidgets; // Where they are on this desktop, and their settings.
    keepPluginStops(current, imported);
}
void keepPluginStops(const Config& current, Config& next) {
    next.pluginStops = current.pluginStops;
}
}
