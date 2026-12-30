#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Which of the enabled plugins need a process now. Nothing here starts one, reads a clock or includes a Windows
// header: every fact and time is given, so that the rules can be checked anywhere without waiting.
namespace dx {
inline constexpr std::size_t pluginMaxStandby=32; // Enabled plugins, as many as the settings file is read for.
inline constexpr std::size_t pluginMaxActive=8;   // Those of them with a process at the same time.
inline constexpr std::uint64_t pluginIdleHibernateMs=30000;

enum class DemandDecision {
    run,          // Start it, or leave it running.
    standby,      // No process: nothing needs one.
    stopIdle,     // It runs, and nothing has needed it for idleHibernateMs.
    suspendScene, // Only what it shows by itself needs it, and the active scene puts that off.
    holdBudget,   // Something needs it, but others that go first have every place.
    stayStopped,  // The user stopped it, it failed, or it is one too many. Nothing here starts it again.
};

struct PluginDemand {
    std::wstring id;
    // What needs it. The first three are the user waiting for it at this moment.
    bool panelOpen{},routedSearch{},actionActive{};
    bool visibleWidget{},hasTopbar{};
    bool alwaysOn{};       // Keeps running with nothing to show, for one that was agreed to work that way.
    bool sceneSuspended{}; // A scene such as a game, a presentation or battery saving is active.
    bool hasUnsavedInput{}; // The running process was given something that only it may hold. It is not ended here.
    bool manuallyStopped{},failedLimited{};
    bool running{};        // It has a process that has not been told to end.
    // When something last needed the running process. Without it the time is not known and it is not ended for it.
    std::optional<std::uint64_t> lastNeededMs;
};
struct PluginDemandConfig {
    std::size_t maxActive=pluginMaxActive,maxStandby=pluginMaxStandby;
    std::uint64_t idleHibernateMs=pluginIdleHibernateMs;
};

inline bool demandedByUser(const PluginDemand& plugin) {
    return plugin.panelOpen||plugin.routedSearch||plugin.actionActive;
}
// Whether anything needs a process. A scene puts off what a plugin shows by itself, never what the user asked for.
inline bool pluginDemanded(const PluginDemand& plugin) {
    return demandedByUser(plugin)||
        (!plugin.sceneSuspended&&(plugin.visibleWidget||plugin.hasTopbar||plugin.alwaysOn));
}
// How long until it has been unused for idleMs; 0 once it has. Right across the wrap of the counter. A clock that
// was set back counts as no time passed.
inline std::uint64_t pluginIdleLeft(std::uint64_t lastNeededMs,std::uint64_t nowMs,std::uint64_t idleMs) {
    auto unused=nowMs-lastNeededMs;
    if(unused>UINT64_MAX/2)unused=0;
    return unused>=idleMs?0:idleMs-unused;
}
// Empty targets: every enabled plugin that offers search is asked. Otherwise only those that are named.
inline bool isSearchTargetAllowed(std::wstring_view id,const std::vector<std::wstring>& targets) {
    return targets.empty()||std::find(targets.begin(),targets.end(),id)!=targets.end();
}

// One decision for each entry, which are in the order the user enabled them. The same entries, time and config
// always give the same decisions.
//
// Places go to: a process with unsaved input, which is never ended to make room; then what the user waits for;
// then visible widgets; then the top bar; then alwaysOn; then processes that are kept a while after their use.
// Among equals one that runs keeps its place, and then the order of the entries counts.
inline std::vector<DemandDecision> evaluatePluginDemand(const std::vector<PluginDemand>& entries,std::uint64_t nowMs,
    const PluginDemandConfig& config={}) {
    std::vector<DemandDecision> decisions(entries.size(),DemandDecision::standby);
    struct Claim { std::size_t at; int rank; bool demanded; };
    std::vector<Claim> claims;
    for(std::size_t at=0;at<entries.size();++at){
        const auto& plugin=entries[at];
        if(at>=config.maxStandby||plugin.manuallyStopped||plugin.failedLimited){
            decisions[at]=DemandDecision::stayStopped;
            continue;
        }
        const bool demanded=pluginDemanded(plugin);
        if(plugin.running&&plugin.hasUnsavedInput)claims.push_back({at,0,demanded});
        else if(demanded)claims.push_back({at,demandedByUser(plugin)?1:plugin.visibleWidget&&!plugin.sceneSuspended?2:
            plugin.hasTopbar&&!plugin.sceneSuspended?3:4,true});
        else if(plugin.sceneSuspended&&(plugin.visibleWidget||plugin.hasTopbar||plugin.alwaysOn))
            decisions[at]=DemandDecision::suspendScene;
        else if(plugin.running){
            if(plugin.lastNeededMs&&!pluginIdleLeft(*plugin.lastNeededMs,nowMs,config.idleHibernateMs))
                decisions[at]=DemandDecision::stopIdle;
            else claims.push_back({at,5,false});
        }
    }
    std::stable_sort(claims.begin(),claims.end(),[&](const Claim& a,const Claim& b){
        if(a.rank!=b.rank)return a.rank<b.rank;
        return entries[a.at].running&&!entries[b.at].running;
    });
    std::size_t used=0;
    for(const auto& claim:claims){
        if(claim.rank==0||used<config.maxActive){
            decisions[claim.at]=DemandDecision::run;
            ++used;
        }else decisions[claim.at]=claim.demanded?DemandDecision::holdBudget:DemandDecision::standby;
    }
    return decisions;
}
} // namespace dx
