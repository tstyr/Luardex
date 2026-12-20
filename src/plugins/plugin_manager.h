#pragma once
#include "plugins/plugin_host.h"
#include <atomic>
#include <functional>

// Runs the plugins the user turned on. One worker thread creates, uses, stops and destroys every
// PluginProcess; callers only hand it ids and read copies of their state, so no plugin can block them.
namespace dx {
inline constexpr size_t pluginMaxRunning=8;

enum class PluginState { starting, running, failed };
struct PluginStatus {
    std::wstring id;
    PluginState state{PluginState::starting};
    std::wstring error;  // Why it is not running.
    DWORD pid{};         // While running.
    std::vector<PluginItem> items; // What it asked to have on the top bar.
    bool operator==(const PluginStatus&) const=default;
};

class PluginManager {
public:
    // changed is called on the worker thread after status() would answer differently; it must only post
    // a message or signal, not call back into the manager.
    PluginManager(fs::path root,std::function<void()> changed,PluginLimits limits={});
    ~PluginManager(); // Stops every plugin and waits for the worker.
    PluginManager(const PluginManager&)=delete;
    PluginManager& operator=(const PluginManager&)=delete;

    void setEnabled(std::vector<std::wstring> ids); // Starts and stops plugins to match.
    void retry();   // Starts the failed ones once more.
    void press(std::wstring id,std::wstring button); // Tells a running plugin that its button was pressed.
    void quit();    // Begins stopping and returns at once; changed is not called afterwards.
    std::vector<PluginStatus> status() const; // In the order of the enabled ids.

private:
    void run();

    const fs::path root_;
    const PluginLimits limits_;
    HANDLE wake_{},arrival_{};
    mutable std::mutex mutex_;
    std::function<void()> changed_;
    std::optional<std::vector<std::wstring>> wanted_;
    std::vector<PluginStatus> status_;
    std::vector<std::pair<std::wstring,std::wstring>> pressed_; // Plugin id and button id.
    bool retry_{},unavailable_{};
    std::atomic<bool> quit_{};
    std::thread worker_;
};
}
