#pragma once
// Hides the text of notifications while a program that records or shares the screen is at work. The rules use the
// standard library only, so that tests/portable can build them; the look at the running processes is for Windows.
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
enum class ShieldMode { automatic, forceOn, forceOff };

struct CaptureApp {
    std::wstring exe;
    bool onlyWithMic{}; // It also runs in the background: counts only while it has the microphone, as in a call.
};
const std::vector<CaptureApp>& defaultCaptureApps();
// The file name at the end of a path. A name alone stays as it is.
std::wstring_view exeName(std::wstring_view path);
// Upper and lower case of the Latin letters are the same, as in the file system.
bool sameExe(std::wstring_view a,std::wstring_view b);
// The entry for this program, or null.
const CaptureApp* findCaptureApp(std::wstring_view path,const std::vector<CaptureApp>& apps);
// running, onMic: file names or paths of the programs that run, and of those that use the microphone.
bool captureDetected(const std::vector<std::wstring>& running,const std::vector<std::wstring>& onMic,
    const std::vector<CaptureApp>& apps);

struct PrivacyShield {
    ShieldMode mode{ShieldMode::automatic};
    bool detected{};
    bool active() const {return mode==ShieldMode::forceOn||(mode==ShieldMode::automatic&&detected);}
    // Automatic with nothing found is the usual state and shows nothing.
    bool shown() const {return detected||mode!=ShieldMode::automatic;}
    // By hand. Goes back to automatic where that is enough.
    void set(bool hide);
    void toggle() {set(!active());}
    // What a look at the processes found. Switched off by hand, it stays off for this recording, not for the next.
    void found(bool capture);
    bool operator==(const PrivacyShield&) const=default;
};

// Whether the text of a notification is hidden: by the setting, which stays as the user left it, or by the shield.
constexpr bool effectiveHideNoticeText(bool cfgHide,bool shieldActive) {return cfgHide||shieldActive;}
// Widgets with what a person wrote or what concerns only them. id: of the widget or of its plugin, such as
// "notes" or "io.github.name.notes". markedPrivate: the widget was marked by hand.
bool isPrivateWidgetId(std::wstring_view id,bool markedPrivate=false);
// The shield as the widgets on the desktop see it: on by hand or by a recorder, or asked for by the scene
// (LayoutProfile::privacyShield). The setting that hides the text of notifications is about those alone: it is the
// user's choice for every day, and does not take the widgets away.
inline bool widgetShieldActive(const PrivacyShield& shield,bool sceneShield) {return shield.active()||sceneShield;}
// Whether a widget of a plugin shows that it is hidden in place of what it has, and takes no input. Either id can
// make it private: "io.github.name.notes" with any widget, or a widget "todo" of any plugin.
bool pluginWidgetShielded(bool shieldActive,std::wstring_view pluginId,std::wstring_view widgetId,bool markedPrivate=false);

#ifdef _WIN32
// The file names of those programs of the list that run in this session. Reads the list of processes that Windows
// keeps and opens none of them. Nothing if Windows does not give the list.
std::optional<std::vector<std::wstring>> runningCaptureApps(const std::vector<CaptureApp>& apps);
#endif
} // namespace dx
