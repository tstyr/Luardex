// Which enabled plugins get a process, by made-up times. No plugin is started here.
#include "plugins/plugin_demand.h"

#include <cstdio>
#include <cstdlib>
#include <initializer_list>

namespace {
using dx::DemandDecision;
using dx::PluginDemand;
using enum dx::DemandDecision;
using Decisions = std::vector<DemandDecision>;

void require(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "plugin demand: %s\n", what);
    std::exit(1);
}

PluginDemand plugin(int number) {
    PluginDemand made;
    made.id = L"test.demand.p" + std::to_wstring(number);
    return made;
}
std::vector<PluginDemand> enabled(int count) {
    std::vector<PluginDemand> made;
    for (int i = 0; i < count; ++i) made.push_back(plugin(i));
    return made;
}
std::vector<PluginDemand> enabled(int count, bool PluginDemand::*need) {
    auto made = enabled(count);
    for (auto& each : made) each.*need = true;
    return made;
}
DemandDecision one(const PluginDemand& entry, std::uint64_t now = 0) {
    return dx::evaluatePluginDemand({entry}, now).front();
}
auto count(const Decisions& decisions, DemandDecision wanted) {
    return std::count(decisions.begin(), decisions.end(), wanted);
}

void checkNothingNeeded() {
    for (const int many : {0, 8, 32}) {
        const auto decisions = dx::evaluatePluginDemand(enabled(many), 1000);
        require(decisions.size() == static_cast<std::size_t>(many) && count(decisions, standby) == many,
            "nothing runs while nothing is needed");
        require(count(dx::evaluatePluginDemand(enabled(many), 1000), run) == 0, "no process at all");
    }
    require(count(dx::evaluatePluginDemand(enabled(8, &PluginDemand::alwaysOn), 0), run) == 8, "alwaysOn runs unasked");
    const auto over = dx::evaluatePluginDemand(enabled(33, &PluginDemand::panelOpen), 0);
    require(over.back() == stayStopped && count(over, stayStopped) == 1, "one more than can be enabled");
}

void checkWake() {
    for (const auto need : {&PluginDemand::panelOpen, &PluginDemand::visibleWidget, &PluginDemand::routedSearch,
             &PluginDemand::actionActive, &PluginDemand::hasTopbar, &PluginDemand::alwaysOn}) {
        auto entry = plugin(0);
        require(one(entry) == standby, "waits before it is needed");
        entry.*need = true;
        require(one(entry) == run, "each need starts it");
        entry.manuallyStopped = true;
        require(one(entry) == stayStopped, "a need does not start what the user stopped");
        entry.running = entry.hasUnsavedInput = true;
        require(one(entry) == stayStopped, "stopping wins over unsaved input");
        entry.manuallyStopped = false;
        entry.failedLimited = true;
        require(one(entry) == stayStopped, "nor what has failed");
    }
}

void checkIdle() {
    auto entry = plugin(0);
    entry.running = true;
    require(one(entry, 999999) == run, "without a time of its last use it is not ended");
    entry.lastNeededMs = 1000;
    require(one(entry, 1000) == run && one(entry, 1000 + 29999) == run, "kept until the time is over");
    require(one(entry, 1000 + 30000) == stopIdle && one(entry, 1000 + 300000) == stopIdle, "ended from then on");
    entry.hasUnsavedInput = true;
    require(one(entry, 1000 + 30000) == run && one(entry, 1000 + 3000000) == run, "not with unsaved input");
    entry.hasUnsavedInput = false;
    entry.visibleWidget = true;
    require(one(entry, 1000 + 30000) == run, "not while it is needed");
    entry.visibleWidget = false;
    entry.running = false;
    require(one(entry, 1000 + 30000) == standby, "one without a process just waits");
    entry.running = true;
    dx::PluginDemandConfig soon;
    soon.idleHibernateMs = 10;
    require(dx::evaluatePluginDemand({entry}, 1009, soon).front() == run &&
        dx::evaluatePluginDemand({entry}, 1010, soon).front() == stopIdle, "another time can be set");
}

void checkClock() {
    auto entry = plugin(0);
    entry.running = true;
    entry.lastNeededMs = 0;
    require(one(entry, 0) == run && one(entry, 29999) == run && one(entry, 30000) == stopIdle, "zero is a time");
    entry.lastNeededMs = UINT64_MAX - 9; // Ten before the counter starts over.
    require(one(entry, UINT64_MAX) == run && one(entry, 29989) == run && one(entry, 29990) == stopIdle, "across the wrap");
    entry.lastNeededMs = 50000;
    require(one(entry, 49000) == run, "a clock set back ends nothing");
    require(dx::pluginIdleLeft(1000, 1000, 30000) == 30000 && dx::pluginIdleLeft(1000, 30999, 30000) == 1 &&
        dx::pluginIdleLeft(1000, 31000, 30000) == 0 && dx::pluginIdleLeft(1000, 900, 30000) == 30000, "what is left");
}

void checkBudget() {
    // In the order they were enabled: four on the top bar, three widgets, three that the user waits for.
    auto entries = enabled(10);
    for (int i = 0; i < 4; ++i) entries[i].hasTopbar = true;
    for (int i = 4; i < 7; ++i) entries[i].visibleWidget = true;
    entries[7].panelOpen = entries[8].routedSearch = entries[9].actionActive = true;
    require(dx::evaluatePluginDemand(entries, 0) ==
        Decisions{run, run, holdBudget, holdBudget, run, run, run, run, run, run}, "the last two of the top bar wait");
    for (auto& each : entries) each.running = true; // As if all could: the running ones do not change the ranks.
    require(dx::evaluatePluginDemand(entries, 0) ==
        Decisions{run, run, holdBudget, holdBudget, run, run, run, run, run, run}, "also when they run");
    for (auto& each : entries) each.running = false;

    entries[2].running = entries[3].running = true;
    require(dx::evaluatePluginDemand(entries, 0) ==
        Decisions{holdBudget, holdBudget, run, run, run, run, run, run, run, run}, "among equals a running one stays");
    entries[2].running = false;
    entries[3].hasUnsavedInput = true;
    for (int i = 0; i < 7; ++i) entries[i].panelOpen = true;
    const auto kept = dx::evaluatePluginDemand(entries, 0);
    require(kept[3] == run && count(kept, run) == 8 && kept[8] == holdBudget && kept[9] == holdBudget,
        "unsaved input keeps its place even from the user's next wish");

    auto always = enabled(9, &PluginDemand::alwaysOn);
    always[8].hasTopbar = true;
    const auto last = dx::evaluatePluginDemand(always, 0);
    require(last[8] == run && last[7] == holdBudget && count(last, holdBudget) == 1, "alwaysOn comes last");

    auto warm = enabled(9);
    for (int i = 0; i < 8; ++i) {
        warm[i].running = true;
        warm[i].lastNeededMs = 0;
    }
    require(count(dx::evaluatePluginDemand(warm, 1), run) == 8, "kept for a while after their use");
    warm[8].hasTopbar = true;
    const auto room = dx::evaluatePluginDemand(warm, 1);
    require(room[8] == run && room[7] == standby && count(room, run) == 8, "but not in the way of one that is needed");

    const auto many = dx::evaluatePluginDemand(enabled(32, &PluginDemand::routedSearch), 0);
    require(count(many, run) == 8 && count(many, holdBudget) == 24 && many[7] == run && many[8] == holdBudget,
        "never more than eight, in the order they were enabled");
}

// A scene puts off what plugins show by themselves. What the user opens, runs or asks for still starts, and unsaved
// input is still not lost.
void checkScene() {
    for (const auto need : {&PluginDemand::visibleWidget, &PluginDemand::hasTopbar, &PluginDemand::alwaysOn}) {
        auto entry = plugin(0);
        entry.*need = entry.sceneSuspended = true;
        require(one(entry) == suspendScene, "not started in a scene");
        entry.running = true;
        entry.lastNeededMs = 0;
        require(one(entry, 1) == suspendScene, "put off at once, not after the idle time");
        entry.hasUnsavedInput = true;
        require(one(entry, 1) == run, "unsaved input is kept in a scene");
        entry.hasUnsavedInput = false;
        for (const auto wish : {&PluginDemand::panelOpen, &PluginDemand::actionActive, &PluginDemand::routedSearch}) {
            entry.*wish = true;
            require(one(entry, 1) == run, "the user's wish wins over the scene");
            entry.*wish = false;
        }
        entry.sceneSuspended = false;
        require(one(entry, 1) == run, "back after the scene");
    }
    auto quiet = plugin(0);
    quiet.sceneSuspended = true;
    require(one(quiet) == standby, "one that shows nothing is not said to wait for the scene");
}

void checkSearchTargets() {
    require(dx::isSearchTargetAllowed(L"a.b", {}), "without targets every one is asked");
    const std::vector<std::wstring> targets{L"a.b", L"c.d"};
    require(dx::isSearchTargetAllowed(L"a.b", targets) && dx::isSearchTargetAllowed(L"c.d", targets), "the named ones");
    require(!dx::isSearchTargetAllowed(L"a.bc", targets) && !dx::isSearchTargetAllowed(L"a", targets) &&
        !dx::isSearchTargetAllowed(L"A.B", targets) && !dx::isSearchTargetAllowed(L"", targets), "and no other");
    require(!dx::isSearchTargetAllowed(L"a.b", {L""}), "an empty name is no broadcast");
    auto entries = enabled(3);
    for (auto& each : entries) each.routedSearch = dx::isSearchTargetAllowed(each.id, {entries[1].id});
    require(dx::evaluatePluginDemand(entries, 0) == Decisions{standby, run, standby}, "only the named one is started");
}

void checkRepeated() {
    auto entries = enabled(12, &PluginDemand::hasTopbar);
    auto decisions = dx::evaluatePluginDemand(entries, 5);
    require(decisions == dx::evaluatePluginDemand(entries, 5), "the same again");
    for (int round = 0; round < 3; ++round) { // Following the decisions leads to no others.
        for (std::size_t i = 0; i < entries.size(); ++i) entries[i].running = decisions[i] == run;
        const auto next = dx::evaluatePluginDemand(entries, 5);
        require(next == decisions, "what was decided stays so once it is done");
        decisions = next;
    }
}
}

int main() {
    checkNothingNeeded();
    checkWake();
    checkIdle();
    checkClock();
    checkBudget();
    checkScene();
    checkSearchTargets();
    checkRepeated();
}
