#pragma once
#include "plugins/plugin_host.h"
#include <array>

// Whether a plugin that stopped on its own is started again, and after how long. It has no window and reads no
// clock: every time is given to it, so that it can be checked without waiting.
namespace dx {
inline constexpr std::array<DWORD,3> pluginRestartDelaysMs{2000,10000,60000}; // As many as one window allows.
inline constexpr ULONGLONG pluginRestartWindowMs=10*60*1000;

// Why a plugin was not started, where its code does not tell it: PluginError::manifest covers several faults, and
// capacity also the lines of a plugin that sends too much. For what the app shows. The last two are no failure: the
// plugin waits for a place among those that run, or for the end of a scene, and starts by itself then.
enum class PluginHold { none, approval, missing, changed, tooMany, budget, scene };

// What may well not happen again: the program ended, stopped answering or broke the protocol. Everything else,
// including a kind added later, stays stopped.
inline bool pluginRestartable(PluginError why) {
    switch(why){
    case PluginError::exited:
    case PluginError::timeout:
    case PluginError::protocol:
    case PluginError::rpc: return true;
    default: return false;
    }
}

struct PluginRestartDecision {
    std::optional<DWORD> delayMs; // Empty: it stays stopped.
    bool limited{};               // Because it has been started again as often as is allowed.
};

// The restarts of one plugin. Once over the limit it says no until reset(), however much later it is asked.
class PluginRestartRule {
public:
    // ran says whether the process had been shown as running. One that never got that far failed to start, which
    // is not something to repeat.
    PluginRestartDecision stopped(PluginError why,bool ran,ULONGLONG now) {
        if(!ran||!pluginRestartable(why))return {};
        if(!limited_){
            size_t recent=0;
            std::optional<ULONGLONG>* unused=nullptr;
            for(auto& at:granted_){
                if(at&&now-*at<pluginRestartWindowMs)++recent;
                else unused=&at;
            }
            if(unused){
                *unused=now;
                return {pluginRestartDelaysMs[recent]};
            }
            limited_=true;
        }
        return {std::nullopt,true};
    }
    void reset() {*this={};} // What the user asks for starts the count over.

private:
    std::array<std::optional<ULONGLONG>,pluginRestartDelaysMs.size()> granted_{};
    bool limited_{};
};
} // namespace dx
