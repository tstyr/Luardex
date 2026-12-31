#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

// Portable restart policy for a plugin that stopped on its own. It has no Windows dependencies, no window and reads
// no clock: every time is given to it, so that it can be checked on any platform without waiting.
namespace dx {
inline constexpr std::array<uint32_t, 3> pluginRestartDelaysMs{2000, 10000, 60000}; // As many as one window allows.
inline constexpr uint64_t pluginRestartWindowMs = 10ull * 60 * 1000;

// Why a plugin was not started, where its code does not tell it: manifest covers several faults, and
// capacity also the lines of a plugin that sends too much. For what the app shows. The last two are no failure: the
// plugin waits for a place among those that run, or for the end of a scene, and starts by itself then.
enum class PluginHold { none, approval, missing, changed, tooMany, budget, scene };

// Portable mirror of PluginError so the restart rules can be tested without plugin_host.h or Windows headers.
enum class PluginRestartReason : uint32_t {
    none,
    manifest,
    unsupported,
    launch,
    rpc,
    timeout,
    protocol,
    exited,
    capacity,
};

// What may well not happen again: the program ended, stopped answering or broke the protocol. Everything else,
// including a kind added later, stays stopped.
inline constexpr bool pluginRestartReasonRestartable(PluginRestartReason why) {
    switch (why) {
    case PluginRestartReason::exited:
    case PluginRestartReason::timeout:
    case PluginRestartReason::protocol:
    case PluginRestartReason::rpc: return true;
    default: return false;
    }
}

struct PluginRestartDecision {
    std::optional<uint32_t> delayMs; // Empty: it stays stopped.
    bool limited{};                  // Because it has been started again as often as is allowed.
};

// The restarts of one plugin. Once over the limit it says no until reset(), however much later it is asked.
class PluginRestartPolicy {
public:
    // ran says whether the process had been shown as running. One that never got that far failed to start, which
    // is not something to repeat.
    PluginRestartDecision stopped(PluginRestartReason why, bool ran, uint64_t nowMs) {
        if (!ran || !pluginRestartReasonRestartable(why)) return {};
        if (!limited_) {
            size_t recent = 0;
            std::optional<uint64_t>* unused = nullptr;
            for (auto& at : granted_) {
                if (at && nowMs >= *at && nowMs - *at < pluginRestartWindowMs) ++recent;
                else unused = &at;
            }
            if (unused) {
                *unused = nowMs;
                return {pluginRestartDelaysMs[recent]};
            }
            limited_ = true;
        }
        return {std::nullopt, true};
    }
    bool limited() const { return limited_; }
    void reset() { *this = {}; } // What the user asks for starts the count over.

private:
    std::array<std::optional<uint64_t>, pluginRestartDelaysMs.size()> granted_{};
    bool limited_{};
};
} // namespace dx
