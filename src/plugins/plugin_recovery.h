#pragma once
#include "plugins/plugin_host.h"
#include "plugins/plugin_restart_policy.h"
#include <cstdint>

// Whether a plugin that stopped on its own is started again, and after how long. Reuses the portable restart policy
// while preserving the existing PluginError / PluginRestartRule API for Windows callers.
namespace dx {
inline constexpr PluginRestartReason pluginRestartReason(PluginError why) {
    switch (why) {
    case PluginError::none: return PluginRestartReason::none;
    case PluginError::manifest: return PluginRestartReason::manifest;
    case PluginError::unsupported: return PluginRestartReason::unsupported;
    case PluginError::launch: return PluginRestartReason::launch;
    case PluginError::rpc: return PluginRestartReason::rpc;
    case PluginError::timeout: return PluginRestartReason::timeout;
    case PluginError::protocol: return PluginRestartReason::protocol;
    case PluginError::exited: return PluginRestartReason::exited;
    case PluginError::capacity: return PluginRestartReason::capacity;
    default: return static_cast<PluginRestartReason>(UINT32_MAX);
    }
}

// What may well not happen again: the program ended, stopped answering or broke the protocol. Everything else,
// including a kind added later, stays stopped.
inline constexpr bool pluginRestartable(PluginError why) {
    return pluginRestartReasonRestartable(pluginRestartReason(why));
}

// The restarts of one plugin. Once over the limit it says no until reset(), however much later it is asked.
class PluginRestartRule {
public:
    // ran says whether the process had been shown as running. One that never got that far failed to start, which
    // is not something to repeat.
    PluginRestartDecision stopped(PluginError why, bool ran, ULONGLONG now) {
        return policy_.stopped(pluginRestartReason(why), ran, static_cast<uint64_t>(now));
    }
    void reset() { policy_.reset(); } // What the user asks for starts the count over.

private:
    PluginRestartPolicy policy_;
};
} // namespace dx
