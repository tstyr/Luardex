#pragma once
#include "plugins/plugin_host.h"
#include <atomic>
#include <functional>

// The coordinator discovers enabled IDs. Each running generation has its own process owner.
namespace dx {
inline constexpr size_t pluginMaxRunning=8;

enum class PluginState { starting, running, failed };
struct PluginStatus {
    std::wstring id;
    PluginState state{PluginState::starting};
    std::wstring error;  // Why it is not running.
    DWORD pid{};         // While running.
    std::vector<PluginItem> items; // What it asked to have on the top bar.
    uint64_t generation{};
    PluginError code{};
    std::wstring phase;
    bool operator==(const PluginStatus&) const=default;
};

// How much of one plugin's log is kept: pluginLogLines a minute, then one note that the rest is dropped.
inline constexpr unsigned pluginLogLines=200;
struct PluginLogBudget {
    enum class Verdict { keep, note, drop };
    ULONGLONG from{};
    unsigned used{};
    Verdict admit(ULONGLONG now) {
        if(!used||now-from>=60000){from=now;used=0;}
        if(used>pluginLogLines)return Verdict::drop;
        return ++used>pluginLogLines?Verdict::note:Verdict::keep;
    }
};
// Receives what a plugin sent as "log", with control characters turned into spaces.
using PluginLogSink=std::function<void(const std::wstring& id,const std::wstring& line)>;

class PluginManager {
public:
    // changed may run on an owner or the coordinator after status() would answer differently; it must only post
    // a message or signal, not call back into the manager. logged calls are serialized.
    PluginManager(fs::path root,std::function<void()> changed,PluginLimits limits={},PluginLogSink logged={},fs::path profile={},
        PluginHostInfo host=luardexPluginHost());
    ~PluginManager(); // Stops every plugin and waits for the worker.
    PluginManager(const PluginManager&)=delete;
    PluginManager& operator=(const PluginManager&)=delete;

    void setEnabled(std::vector<std::wstring> ids); // Starts and stops plugins to match.
    void setTheme(PluginTheme theme);
    void settingsChanged(std::wstring id);
    void retry();   // Starts the failed ones once more.
    void restart(std::wstring id); // Replaces only an enabled generation.
    void press(std::wstring id,std::wstring button,uint64_t generation=0); // Tells a running plugin that its button was pressed.
    void quit();    // Begins stopping and returns at once; changed is not called afterwards.
    std::vector<PluginStatus> status() const; // In the order of the enabled ids.

private:
    void run();
    void publish(const PluginStatus& status);

    const fs::path root_;
    const PluginLimits limits_;
    const fs::path profile_;
    const PluginHostInfo host_;
    const PluginLogSink logged_;
    HANDLE wake_{};
    mutable std::mutex mutex_;
    std::mutex logMutex_;
    std::function<void()> changed_;
    std::optional<std::vector<std::wstring>> wanted_;
    std::vector<PluginStatus> status_;
    struct Press { uint64_t generation; std::wstring button; };
    std::vector<Press> pressed_;
    std::vector<std::wstring> restart_;
    std::optional<PluginTheme> theme_;
    std::vector<std::wstring> reloadSettings_;
    bool retry_{},themeDirty_{};
    std::atomic<bool> quit_{};
    std::thread worker_;
};
}
