#pragma once
#include "plugins/plugin_demand.h"
#include "plugins/plugin_host.h"
#include "plugins/plugin_recovery.h"
#include <atomic>
#include <functional>
#include <map>

// The coordinator discovers enabled IDs. Each running generation has its own process owner.
namespace dx {
inline constexpr size_t pluginMaxRunning=pluginMaxActive; // At the same time, of the pluginMaxStandby enabled.

inline constexpr size_t pluginWidgetsShown=8; // Across all plugins.

// The phase of a plugin that the user stopped: it is not running, and that is not a failure.
inline constexpr wchar_t pluginStoppedPhase[]=L"stopped";

// idle: enabled and without a process until something needs it (plugin_demand.h). PluginStatus::hold says when it is
// needed already and has to wait. recovering: it stopped on its own and is started again shortly.
enum class PluginState { starting, running, failed, idle, recovering };
// A quick action of an enabled plugin, for whatever offers it to the user.
enum class PluginQuickActionState { ready, running, failed };
struct PluginQuickAction {
    std::wstring plugin,pluginName,id,label,description;
    wchar_t glyph{};
    bool enabled{true}; // False while the plugin cannot be started: it failed, was stopped or is one too many.
    PluginQuickActionState state{};
    // One line about the last use; empty before the first and while running. Kept until the next use of the
    // same action, or until the plugin is turned off or restarted.
    std::wstring message;
    bool operator==(const PluginQuickAction&) const=default;
};
// A widget on screen, as the app asks for it.
struct PluginWidgetRequest {
    std::wstring plugin,widget;
    std::vector<PluginValue> values; // Its settings, in the order the manifest declares them.
    std::optional<WidgetRoom> room;  // The space for its parts. A change asks the plugin to draw it again.
    std::wstring style{};            // The look that was picked, as is.
    bool operator==(const PluginWidgetRequest&) const=default;
};
// A widget of a plugin while it is on screen.
struct PluginWidgetState {
    std::wstring id;
    std::shared_ptr<const ViewNode> view; // Null until the plugin has answered.
    uint64_t inputs{};                    // The number of the last input this view reflects; 0 again once it left the screen.
    bool operator==(const PluginWidgetState&) const=default;
};
// The panel of a plugin while it is open.
struct PluginPanelState {
    std::wstring id;
    std::shared_ptr<const ViewNode> view; // Null until the plugin has answered.
    uint64_t inputs{};                    // The number of the last input this view reflects.
    bool operator==(const PluginPanelState&) const=default;
};
// What a plugin offers for the launcher query numbered generation.
struct PluginSearchState {
    uint64_t generation{};
    std::vector<PluginSearchResult> results;
    bool operator==(const PluginSearchState&) const=default;
};
struct PluginStatus {
    std::wstring id;
    PluginState state{PluginState::starting};
    std::wstring error;  // Why it is not running.
    DWORD pid{};         // While running.
    std::vector<PluginItem> items; // What it asked to have on the top bar.
    uint64_t generation{};
    PluginError code{};
    std::wstring phase;
    std::optional<PluginPanelState> panel;
    std::wstring name; // From its manifest, once it has started.
    std::vector<PluginWidgetState> widgets; // The requested ones it declares, in the order requested.
    std::optional<PluginSearchState> search; // Its answer to the query now in the launcher, once there.
    std::vector<PluginQuickAction> actions;  // What it declares, once its manifest was approved.
    // While recovering: when it is started again, by the manager's clock, and how long that wait was set to.
    ULONGLONG restartAt{};
    DWORD restartDelayMs{};
    bool restartLimited{}; // Failed for good: it was started again as often as one window allows.
    PluginHold hold{};     // Why it was not started, where code does not tell it. While idle: what it waits for.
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
    // clock counts milliseconds and times the automatic restarts; it is GetTickCount64 unless a test gives one.
    PluginManager(fs::path root,std::function<void()> changed,PluginLimits limits={},PluginLogSink logged={},fs::path profile={},
        PluginHostInfo host=luardexPluginHost(),std::function<ULONGLONG()> clock={});
    ~PluginManager(); // Stops every plugin and waits for the worker.
    PluginManager(const PluginManager&)=delete;
    PluginManager& operator=(const PluginManager&)=delete;

    // The plugins that may run, at most pluginMaxStandby. One with a top bar item runs from now on; the others are
    // started when a widget of theirs is on screen, or a panel, an action or the search needs them, and are ended
    // again once they have been unused for a while. At most pluginMaxRunning run at the same time.
    void setEnabled(std::vector<std::wstring> ids);
    // While a scene such as a game, a presentation or battery saving is active, plugins run only for what the user
    // opens, runs or searches for. The top bar items and the widgets wait for its end. A process that was given input
    // goes on running, as it may be the only one to hold it.
    void setSceneSuspended(bool suspended);
    // How long a process is kept after its last use; PluginLimits::idleMs until this is called.
    void setIdleHibernateMs(uint64_t ms);
    // Config::pluginStops: what is not sent, whatever a plugin declares. At start-up it goes before setEnabled, so
    // that a plugin is never told anything on the way up.
    void setStops(std::vector<std::wstring> stops);
    void setTheme(PluginTheme theme);
    // The media now playing, for running plugins that declare events:media. Only the newest is kept.
    void setMedia(PluginMedia media);
    // The program now in front, for running plugins that declare events:window. Only the newest is kept, and
    // nothing while none of them runs.
    void setForeground(std::wstring app);
    bool wantsForeground() const; // A running plugin declares events:window.
    // For running plugins that declare events:power and events:display. Only the newest is kept.
    void setPower(PluginPower power);
    void setDisplay(PluginDisplay display);
    // For running plugins that declare events:network and events:apps. Only the newest is kept, and nothing
    // while none of them runs.
    void setNetwork(PluginNetwork network);
    void setApps(std::vector<std::wstring> paths);
    // For running plugins that declare events:weather. Only the newest is kept.
    void setWeather(PluginWeather weather);
    bool wantsNetwork() const;
    bool wantsApps() const;
    // Asked for, and no value held yet: the only time a change of the plugins themselves needs a reading.
    bool needsNetwork() const;
    bool needsApps() const;
    void settingsChanged(std::wstring id);
    void retry();   // Starts the failed ones once more.
    void restart(std::wstring id); // Replaces only an enabled generation.
    // Stops an enabled plugin without turning it off. It stays stopped until restart() or retry().
    void stop(std::wstring id);
    // While on, each running plugin is measured once a second. While off, nothing is read and nothing wakes for it.
    void setMonitoring(bool on);
    std::vector<PluginUsage> usage() const; // One for each enabled id, in their order.
    void press(std::wstring id,std::wstring button,uint64_t generation=0); // Tells a running plugin that its button was pressed.
    void quit();    // Begins stopping and returns at once; changed is not called afterwards.
    // One panel is open at a time; opening another closes it. The request stays across a restart of the
    // plugin, so that a failed panel can be tried again. A panel is only drawn while it is open.
    void openPanel(std::wstring id,std::wstring panel);
    void closePanel();
    // A part of the shown panel was used. Returns a number that PluginPanelState::inputs reaches once a view
    // reflects it, or 0 if the view does not take this input. Only the newest waiting value of a slider is sent,
    // and only the newest waiting text of a field that is being typed in.
    uint64_t panelInput(const std::wstring& id,PluginPanelInput input);
    // The widgets on screen now, at most pluginWidgetsShown; pass none of those that are covered or the
    // session cannot show. Each is drawn after the plugin asks, at most once a second unless it was just used. One
    // that shows the art of the track may, when setMedia names another one, be drawn up to two turns ahead, which it
    // gives back afterwards at one and a half times the usual spacing (widgetDue).
    void setWidgets(std::vector<PluginWidgetRequest> widgets);
    // As panelInput, for a part of a shown widget. The number reaches PluginWidgetState::inputs.
    uint64_t widgetInput(const std::wstring& id,const std::wstring& widget,PluginPanelInput input);
    // While Windows saves battery: each widget is drawn at most once in PluginLimits::widgetSavingMs, except for
    // that long after it was used.
    void setWidgetSaving(bool on);
    // The text in the launcher search; empty when it is cleared or closed. Running plugins that offer search and
    // declare launcher:query are asked for candidates without being waited for. Returns the number their
    // answers carry. The text is kept out of status() and logs.
    uint64_t setSearch(std::wstring query);
    // Who is given the text: every plugin that offers search while empty, otherwise only those named, and no other is
    // started for it either. Set it before the text it is for. A text that is there already is taken back from those
    // that are now left out, and does not go to those that were left out before until setSearch() gives it once more.
    void setSearchTargets(std::vector<std::wstring> pluginIds);
    // Tells the plugin that a candidate was chosen. Refused unless it is in the answer status() shows for the
    // current query.
    bool activateSearch(const std::wstring& id,const std::wstring& result,uint64_t generation);
    std::vector<PluginStatus> status() const; // In the order of the enabled ids.
    // Rounds the coordinator has finished and the plugin workers it held at the end of the last one. Tests use
    // them to know that it has looked at its clock and has cleared an ended worker away.
    uint64_t rounds() const { return rounds_; }
    size_t workers() const { return workers_; }
    // In the order of the enabled ids and, within a plugin, of its manifest.
    std::vector<PluginQuickAction> quickActions() const;
    // Returns at once; the outcome shows in quickActions(). Starts the plugin if it waits for this. Ignored while
    // the same action runs and for an action that is not listed or not enabled. Fails with a message where no place
    // can be made for the plugin.
    void runQuickAction(const std::wstring& plugin,const std::wstring& action);

private:
    void run();
    void startupFailedLocked(std::vector<std::wstring> ids);
    void publish(const PluginStatus& status);
    void publishLocked(const PluginStatus& status); // With mutex_ held.
    // A process ended on its own: decides whether it is started again and publishes that.
    void publishStopped(PluginStatus& status,bool ran);

    const fs::path root_;
    const PluginLimits limits_;
    const fs::path profile_;
    const PluginHostInfo host_;
    const PluginLogSink logged_;
    const std::function<ULONGLONG()> clock_;
    std::atomic<bool> mitigationsNoted_{};
    std::atomic<uint64_t> rounds_{};
    std::atomic<size_t> workers_{};
    HANDLE wake_{};
    bool startupFailed_{}; // Protected by mutex_, like wanted_.
    mutable std::mutex mutex_;
    std::mutex logMutex_;
    std::function<void()> changed_;
    std::optional<std::vector<std::wstring>> wanted_;
    std::vector<PluginStatus> status_;
    struct Press { uint64_t generation; std::wstring button; };
    std::vector<Press> pressed_;
    std::vector<std::wstring> restart_,stop_;
    // What is counted for an id across its restarts, and the newest measurement of it.
    struct Record { PluginUsage usage; uint64_t messagesBefore{}; ULONGLONG startedAt{}; PluginRestartRule restarts; };
    std::map<std::wstring,Record> records_;
    bool monitoring_{},monitoringDirty_{};
    struct PanelRequest { std::wstring plugin,panel; uint64_t sequence; };
    struct PanelInput { uint64_t sequence; PluginPanelInput input; };
    struct WidgetInput { uint64_t sequence; std::wstring plugin,widget; PluginPanelInput input; };
    struct LeftInput { std::wstring plugin,panel; PluginPanelInput input; };
    std::optional<PanelRequest> panel_;
    std::vector<PanelInput> inputs_; // For panel_, oldest first.
    // Texts that still waited when their panel was left. They are sent before its plugin is told so.
    std::vector<LeftInput> leftInputs_;
    void leavePanel(); // With mutex_ held, before panel_ changes.
    uint64_t sequence_{};
    bool panelDirty_{}; // Something about the panel, the widgets or the quick actions changed.
    std::vector<PluginWidgetRequest> widgets_;
    std::vector<WidgetInput> widgetInputs_; // Oldest first.
    // The last view of each widget that is no longer asked for, from the process it came from.
    struct LeftWidget { std::wstring plugin,widget; uint64_t generation; std::shared_ptr<const ViewNode> view; };
    std::vector<LeftWidget> leftWidgets_;
    bool widgetSaving_{};
    uint64_t tracks_{}; // Changes of the track, counted while widgets are shown.
    std::wstring searchQuery_;
    uint64_t searchGeneration_{};
    struct Chosen { std::wstring plugin,result; uint64_t generation; };
    std::vector<Chosen> chosen_;
    std::map<std::wstring,ULONGLONG> choseAt_; // By plugin, when a candidate of it was last chosen.
    std::vector<std::wstring> searchTargets_;
    // The targets there have been since searchQuery_ was given. Only a plugin that all of them allow is given it.
    std::vector<std::vector<std::wstring>> searchRoutes_;
    bool searchRouted(const std::wstring& plugin) const; // With mutex_ held.
    bool sceneSuspended_{};
    uint64_t idleMs_{limits_.idleMs};
    // By plugin, the generation that was given input or ran an action. What came of it may be nowhere but in that
    // process, and a plugin cannot say so: it is not ended for being unused, for a scene or to make room.
    std::map<std::wstring,uint64_t> touched_;
    std::optional<PluginTheme> theme_;
    std::optional<PluginMedia> media_;
    std::optional<std::wstring> foreground_;
    std::optional<PluginPower> power_;
    std::optional<PluginDisplay> display_;
    std::optional<PluginNetwork> network_;
    std::optional<std::vector<std::wstring>> apps_;
    std::optional<PluginWeather> weather_;
    unsigned weatherListeners_{}; // Running plugins that receive it.
    unsigned networkListeners_{},appListeners_{};
    unsigned mediaListeners_{},windowListeners_{}; // Running plugins that receive each.
    unsigned systemListeners_{}; // Those that receive power or display events.
    bool eventsDirty_{};
    struct ActionRun { PluginQuickActionState state{}; std::wstring message; bool queued{}; };
    std::map<std::pair<std::wstring,std::wstring>,ActionRun> actions_; // By plugin and action id.
    std::vector<std::wstring> reloadSettings_;
    bool retry_{},themeDirty_{};
    std::vector<std::wstring> stops_;
    // By plugin, the search that was there when its launcher:query was last found stopped.
    std::map<std::wstring,uint64_t> queryStopped_;
    // By pluginStopKey, how often it has been allowed again.
    std::map<std::wstring,uint64_t> allowedAgain_;
    std::atomic<bool> quit_{};
    std::thread worker_;
};
}
