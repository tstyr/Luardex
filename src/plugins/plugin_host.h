#pragma once
#include "plugins/plugin_manifest.h"
#include "plugins/plugin_metrics.h"
#include "plugins/plugin_protocol.h"
#include "plugins/plugin_view.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <stop_token>

// Runs one plugin as a child process. Separating processes keeps a crash or hang of the plugin out of the
// app; it is not a sandbox, and the plugin has the user's rights. Every call blocks for at most its timeout,
// so a caller with a window makes these calls from a worker thread. One thread uses a PluginProcess.
namespace dx {
enum class PluginError { none, manifest, unsupported, launch, rpc, timeout, protocol, exited, capacity };
// Something the user did with a part of a panel or a widget. Exactly one of number, on, item and text is set, or none for a button.
struct PluginPanelInput {
    std::wstring id;                  // The part.
    std::optional<double> number;     // slider
    std::optional<bool> on;           // toggle
    std::wstring item;                // list: the chosen row
    std::optional<std::wstring> text; // field: all of it, which may be nothing. It is never logged.
    bool committed{};                 // field: Enter was pressed; otherwise a live field is being typed in.
};
const char* pluginErrorName(PluginError code);
inline constexpr size_t pluginIncomingBytes=256*1024,pluginOutgoingBytes=128*1024;
// Protections of Windows that most programs run unchanged with, given to the plugin's process. Not given: forced
// relocation, control flow guard, no dynamic code and required signatures, which would stop plugins that run
// today, and "prefer System32", which would change which DLL of the plugin's own folder is loaded. What a plugin
// starts inherits the two bans on images, so that it cannot start a program from a share.
inline constexpr DWORD64 pluginMitigations=PROCESS_CREATION_MITIGATION_POLICY_DEP_ENABLE|
    PROCESS_CREATION_MITIGATION_POLICY_BOTTOM_UP_ASLR_ALWAYS_ON|
    PROCESS_CREATION_MITIGATION_POLICY_HIGH_ENTROPY_ASLR_ALWAYS_ON|
    PROCESS_CREATION_MITIGATION_POLICY_EXTENSION_POINT_DISABLE_ALWAYS_ON|
    PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON|
    PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON;
// Windows also applies the two bans on images to the program itself, and each of them alone refused a program on a
// share, so a plugin installed on one is given neither and keeps the others. driveType is what GetDriveTypeW says
// of the root of the path.
constexpr bool pluginPathOnNetwork(std::wstring_view path,UINT driveType) {
    if(driveType==DRIVE_REMOTE)return true;
    if(!path.starts_with(L"\\\\"))return false;
    path.remove_prefix(2);
    // \\?\ and \\.\ name this computer's own volumes, except in the long form of a share.
    if(path.starts_with(L"?\\")||path.starts_with(L".\\"))return path.substr(2).starts_with(L"UNC\\");
    return true;
}
constexpr DWORD64 pluginMitigationsFor(DWORD64 asked,bool onNetwork) {
    return onNetwork?asked&~(PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON|
        PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON):asked;
}
// What the job of a plugin may not do. The clipboard, other windows and input stay open to it.
inline constexpr DWORD pluginUiRestrictions=JOB_OBJECT_UILIMIT_EXITWINDOWS|JOB_OBJECT_UILIMIT_DISPLAYSETTINGS|
    JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS|JOB_OBJECT_UILIMIT_DESKTOP;
struct PluginLimits {
    DWORD startMs{3000},requestMs{500},stopMs{500};
    DWORD actionMs{3000};  // To answer a quick action.
    DWORD idleMs{30000};   // A plugin that only has quick actions is ended this long after the last one.
    DWORD widgetSavingMs{5000}; // Between two drawings of a widget while Windows saves battery (setWidgetSaving).
    size_t queuedLines{256};                 // More unread messages than this ends the plugin.
    size_t memoryBytes{256ull*1024*1024};    // Per process.
    DWORD processes{4};                      // The plugin and what it starts.
    // Of all processors together, as a hard cap on the plugin and what it starts, so that a runaway one
    // leaves the rest of the computer usable. 0 leaves it free.
    DWORD cpuPercent{25};
    DWORD64 mitigations{pluginMitigations}; // PROCESS_CREATION_MITIGATION_POLICY_* flags; 0 asks for none.
    bool restart{true}; // The manager starts again a plugin that stopped on its own (plugin_recovery.h).
};

// How a quick action ended. message is one line from the plugin, or empty.
struct PluginActionResult {
    bool done{};
    std::wstring message;
};
inline constexpr size_t pluginActionMessageUnits=200;

class PluginProcess {
public:
    // host is what initialize announces and what the manifest's requirements are checked against. dataFolder is told
    // with it (pluginDataFolder); without one the plugin is given none.
    explicit PluginProcess(PluginManifest manifest,PluginLimits limits={},std::stop_token cancel={},
        PluginHostInfo host=luardexPluginHost(),
        fs::path dataFolder={});
    ~PluginProcess() { stop(); }
    PluginProcess(const PluginProcess&)=delete;
    PluginProcess& operator=(const PluginProcess&)=delete;

    bool start();  // Launches and agrees on the API version. Once per object, whatever the outcome.
    std::optional<std::vector<PluginItem>> render(std::wstring_view target); // "topbar" or "widget"
    // Permissions the user has stopped. What they cover is not sent from here on, whatever the manifest declares. What
    // still waits for a plugin that is slow to read is dropped; only what its pipe has taken cannot be taken back.
    void withhold(std::vector<std::wstring> permissions);
    // Refused without the matching permission: "theme.changed" needs "events:theme".
    bool sendEvent(std::wstring_view name,const winrt::Windows::Data::Json::JsonObject& data);
    bool sendAction(std::wstring_view buttonId);
    // Asks for one of the declared quick actions and waits for the outcome. An error answer is an action that
    // was not done; no answer in actionMs ends the plugin, as for any request, and gives nothing.
    std::optional<PluginActionResult> runQuickAction(std::wstring_view id);
    // The panel calls are refused, without ending the plugin, unless its manifest offers "panel".
    std::optional<ViewNode> renderPanel(std::wstring_view panel);
    bool sendPanelInput(std::wstring_view panel,const PluginPanelInput& input);
    bool sendPanelState(std::wstring_view panel,bool open); // "panel.opened" or "panel.closed"
    // Likewise for a widget the manifest declares. values are its settings, in the order declared. room is the
    // space for its parts, told to the plugin by a host that announces "widget-size". style is the look that was
    // picked, likewise with "widget-style"; for one that is not declared the first one is told.
    std::optional<ViewNode> renderWidget(std::wstring_view widget,const std::vector<PluginValue>& values={},
        std::optional<WidgetRoom> room={},std::wstring_view style={});
    bool sendWidgetInput(std::wstring_view widget,const PluginPanelInput& input);
    bool sendWidgetState(std::wstring_view widget,bool shown); // "widget.shown" or "widget.hidden"
    // The launcher search, refused unless the manifest offers it. Asking does not wait: the answer is taken
    // later, and one question is out at a time.
    bool sendSearch(std::wstring_view query,uint64_t generation);
    ULONGLONG searchDeadline() const {return searchDeadline_;}
    static constexpr bool onTime(ULONGLONG received,ULONGLONG deadline) {return received<deadline;}
    // The answer to the question out, once it has arrived. An error answer is an empty one.
    std::optional<std::vector<PluginSearchResult>> takeSearch();
    bool cancelSearch(uint64_t generation); // Tells the plugin that its answer is no longer wanted.
    void abandonSearch();                   // A later answer to the question out is ignored.
    bool activateSearch(std::wstring_view result,uint64_t generation);
    void stop();

    bool running() const;
    bool connected() const; // Its output is still open, so it can still say something.
    // The event is signaled when the plugin has sent something or closed its output. Set it before start().
    void signalOnArrival(HANDLE event) { arrival_=event; }
    bool requestStop();     // True if shutdown was queued now. stop() then does not ask or wait again.
    bool waitForExit(DWORD ms) const;
    HANDLE processHandle() const { return process_; } // Signaled once the plugin itself has exited.
    DWORD processId() const { return pid_; }
    const std::wstring& sdkVersion() const { return sdkVersion_; } // What the plugin said; empty for old SDKs.
    bool takeInvalidated(); // The plugin asked to be rendered again.
    const PluginTraffic& traffic() const { return traffic_; }
    std::optional<PluginResources> resources() const; // Empty when it is not running.
    bool cpuLimited() const { return cpuLimited_; }   // False when Windows refused the cap.
    bool mitigationsRefused() const { return mitigationsRefused_; } // Windows did not take them; it runs without.
    DWORD uiRestrictions() const; // Read from the job. 0 when Windows refused them.
    std::vector<std::wstring> takeLog();
    std::wstring error() const;
    PluginError errorCode() const;
    std::wstring errorPhase() const;

private:
    std::optional<ViewNode> renderView(const winrt::Windows::Data::Json::JsonObject& params,const wchar_t* what);
    bool sendInput(const wchar_t* target,std::wstring_view name,const PluginPanelInput& input);
    std::optional<winrt::Windows::Data::Json::JsonObject> request(std::wstring_view method,
        const winrt::Windows::Data::Json::JsonObject& params,DWORD timeout,bool* refused=nullptr);
    bool send(std::string line,std::wstring permission={}); // permission: what the line is told by, if by any.
    void handle(const PluginMessage& message,ULONGLONG received);
    void drain();
    void fail(std::wstring reason,PluginError code=PluginError::launch); // Records the first reason and ends the plugin's processes.
    void readLoop();
    void writeLoop();

    bool withheld(std::wstring_view permission) const;

    PluginManifest manifest_;
    std::vector<std::wstring> withheld_;
    PluginLimits limits_;
    std::stop_token cancel_;
    PluginHostInfo host_;
    fs::path dataFolder_;
    std::wstring sdkVersion_;
    HANDLE job_{},process_{},input_{},output_{};
    DWORD pid_{};
    int nextId_{};
    // Searches are numbered apart, so that a late answer is told from an answer to the wrong request.
    static constexpr int searchIdBase=1<<30;
    int nextSearchId_{searchIdBase},searchId_{}; // searchId_ is 0 while no answer is awaited.
    ULONGLONG searchDeadline_{};
    std::optional<std::vector<PluginSearchResult>> searchAnswer_;
    bool invalidated_{},started_{},asked_{},cpuLimited_{},mitigationsRefused_{};
    PluginTraffic traffic_;
    HANDLE arrival_{};
    std::vector<std::wstring> log_;
    mutable std::mutex mutex_;
    std::condition_variable received_,queued_;
    struct Incoming {std::string line;ULONGLONG received;};
    std::deque<Incoming> incoming_;
    struct Outgoing {std::string line;std::wstring permission;};
    std::deque<Outgoing> outgoing_;
    bool readerDone_{},stopping_{};
    std::wstring error_,phase_{L"initialize"},errorPhase_;
    PluginError code_{};
    size_t incomingBytes_{},outgoingBytes_{};
    std::thread reader_,writer_;
};
}
