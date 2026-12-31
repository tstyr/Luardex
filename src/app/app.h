#pragma once
// App and the shared implementation helpers.
#include "app/app_ids.h"
#include "app/ui_text.h"
#include "core/storage.h"
#include "app/app_types.h"
#include "app/lifetime.h"
#include "app/settings_save.h"
#include "app/surface_menu.h"
#include "services/catalog_worker.h"
#include "app/accessibility.h"
#include "app/tool/action_palette.h"
#include "app/tool/launcher_layout.h"
#include "app/tool/launcher_motion.h"
#include "app/tool/launcher_pages.h"
#include "app/tool/launcher_backdrop.h"
#include "app/tool/launcher_icons.h"
#include "app/tool/settings_choices.h"
#include "app/refresh_delay.h"
#include "app/appbar_state.h"
#include "plugins/plugin_gallery.h"
#include "core/common.h"
#include "desktop/video_losses.h"
#include "desktop/wallpaper.h"
#include "app/panels/wallpaper_pane.h"
#include "desktop/window_tracker.h"
#include "recovery/recovery.h"
#include "core/data_profile.h"
#include "services/services.h"
#include "services/mic_monitor.h"
#include "services/notice_timing.h"
#include "services/privacy_shield.h"
#include "services/bluetooth.h"
#include "services/wifi.h"
#include "app/panels/control_center.h"
#include "app/panels/control_rows.h"
#include "app/panels/list_pane.h"
#include "app/panels/mixer_panel.h"
#include "app/panels/notice_banner.h"
#include "app/panels/notice_pane.h"
#include "app/bar/activity_pill.h"
#include "app/bar/taskbar_peek.h"
#include "app/dock/dock_space.h"
#include "app/dock/dock_images.h"
#include "services/config_effects.h"
#include "services/weather.h"
#include "desktop/widget.h"
#include "plugins/plugin_manager.h"
#include "plugins/plugin_package.h"
#include "plugins/plugin_package_work.h"
#include "plugins/widget_idle.h"
#include "plugins/widget_history.h"
#include "plugins/widget_place.h"
#include "graphics/design.h"
#include "graphics/ambient_color.h"
#include "services/theme_pack.h"
#include "graphics/capsule_trace.h"
#include "services/tray_apps.h"
#include "services/ime_status.h"
#include "graphics/glass.h"
#include "graphics/crossfade.h"
#include "graphics/motion_stage.h"
#include "graphics/wave.h"
#include "graphics/icon_images.h"
#include "graphics/icon_cache.h"
#include "services/system_data.h"
#include "update/state.h"
#include "services/audio_spectrum.h"
#include "graphics/thumbnails.h"
#include "services/search_logic.h"
#include "services/launcher_usage.h"
#include "graphics/control_input.h"
#include "app/debug/konami.h"
#include "app/debug/frame_probe.h"
#include "app/debug/debug_cell.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <imm.h>
#include <propkey.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <uxtheme.h>
#include <wtsapi32.h>
#include <winrt/base.h>
#include <chrono>
#include <map>
#include <memory>
#include <numeric>
#include <mutex>
#include <thread>
#include <unordered_map>
#include "app/panels/weather_art.h"
#include "app/panels/weather_chart.h"
#include "app/panels/plugin_view_pane.h"

// Defined by <oleacc.h>. weather_ui.cpp includes it after <initguid.h>.
struct IAccPropServices;

namespace dx {
bool updaterRunning();                 // Whether any updater is at work, this program's or another.
const wchar_t* updateChannelName(int channel);
inline constexpr int tooltipHeight=29;
inline constexpr int mediaTimelineTop=156;
// Every module with text puts its icon in the same slot and starts the text at the same place.
inline constexpr int barIconSlot=7,barIconSlotSize=20,barGlyph=18,barTextInset=33;
inline constexpr int mediaTitleLeftInset=barTextInset,mediaTitleRightInset=32;
inline constexpr int galleryPageSize=6;
inline constexpr int gridMaxItems=40;
inline constexpr std::array modulePanels{Panel::closed,Panel::closed,Panel::media,Panel::closed,Panel::calendar,
    Panel::notice,Panel::control,Panel::closed,Panel::weather};
inline constexpr int weatherPanelInset=ui::panelInset,weatherPanelHeight=471,weatherFooterOffset=38;
// New pages go at the end: the others are referred to by number.
// The debug page stays last: it is listed only while the debug menu is unlocked (App::settingsPageCount).
inline const std::array<const wchar_t*,17> pages{L"一般", L"外観", L"トップバー", L"Dock", L"壁紙", L"ウィジェット", L"メディア",L"通知",L"天気",L"監視",L"ショートカット",L"パフォーマンス",L"互換性・復旧",L"情報",L"プラグイン",L"ランチャー",L"デバッグ"};
inline constexpr int weatherPage=8, aboutPage=13, pluginsPage=14, launcherPage=15, debugPage=16;
inline const std::array<const wchar_t*,9> modules{L"検索",L"タスクビュー",L"メディア",L"CPU / RAM",L"時計",L"通知",L"操作",L"",L"天気"};
using ui::Glyph;
using Palette=ui::Theme;
inline constexpr std::array<Glyph,9> moduleGlyphs{Glyph::search,Glyph::workspaces,Glyph::music,Glyph::chart,Glyph::clock,
    Glyph::bell,Glyph::controls,Glyph::wallpaper,Glyph::cloud};
inline constexpr std::array<Glyph,17> pageGlyphs{Glyph::settings,Glyph::palette,Glyph::controls,Glyph::dock,Glyph::wallpaper,
    Glyph::widgets,Glyph::music,Glyph::bell,Glyph::cloud,Glyph::chart,Glyph::keyboard,Glyph::brightness,Glyph::shield,Glyph::info,
    Glyph::plus,Glyph::grid,Glyph::bug};
static_assert(std::tuple_size_v<decltype(pages)> ==std::tuple_size_v<decltype(pageGlyphs)>);
inline void fill(HDC dc, RECT rect, COLORREF color) {
    auto brush=CreateSolidBrush(color);
    FillRect(dc,&rect,brush);
    DeleteObject(brush);
}
inline void rounded(HDC dc,RECT r,int radius,COLORREF c,bool outline=false) {
    auto brush=CreateSolidBrush(c);
    auto pen=CreatePen(PS_SOLID,1,c);
    auto oldBrush=SelectObject(dc,outline ? GetStockObject(NULL_BRUSH) : brush);
    auto oldPen=SelectObject(dc,outline ? pen : GetStockObject(NULL_PEN));
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius*2,radius*2);
    SelectObject(dc,oldBrush); SelectObject(dc,oldPen);
    DeleteObject(brush); DeleteObject(pen);
}
inline void crop(HWND window,int w,int h,int radius) { ui::clipSurface(window,w,h,radius); }
inline std::wstring clockText(const SYSTEMTIME* local=nullptr) {
    wchar_t time[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,0,local,L"HH':'mm",time,64);
    return time;
}
inline std::wstring pct(int value) { return value<0?L"—":std::to_wstring(value)+L"%"; }
inline std::wstring filename(const std::wstring& value) { return fs::path(value).filename().wstring(); }
inline fs::path pluginFolder() { const auto data=dataPath(); return data.empty()?fs::path{}:data/L"plugins"; }
// extension: what a name typed without one is saved as.
inline std::wstring selectFile(HWND owner,const wchar_t* filter,bool save=false,const wchar_t* extension=L"json") {
    std::wstring value(32768,L'\0');
    OPENFILENAMEW of{sizeof(of)};
    of.hwndOwner=owner; of.lpstrFile=value.data(); of.nMaxFile=static_cast<DWORD>(value.size());
    of.lpstrFilter=filter; of.lpstrDefExt=save?extension:nullptr;
    of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(save?GetSaveFileNameW(&of):GetOpenFileNameW(&of))) {
        if (const auto error=CommDlgExtendedError()) {
            const auto message=L"ファイル選択画面でエラーが発生しました。\n"+errorHex(static_cast<HRESULT>(error));
            log(message);
            MessageBoxW(owner,message.c_str(),L"ファイルの選択",MB_OK|MB_ICONWARNING);
        }
        return {};
    }
    value.resize(wcslen(value.c_str()));
    return value;
}
inline bool isVideo(const std::wstring& path) {
    auto ext=fs::path(path).extension().wstring();
    constexpr std::wstring_view options[]{L".mp4",L".m4v",L".mov",L".webm",L".wmv",L".mkv",L".avi"};
    return std::any_of(std::begin(options),std::end(options),[&](auto option){return equal(ext,option);});
}
inline void activate(HWND window) {
    if (!IsWindow(window)) return;
    if (IsIconic(window)) ShowWindowAsync(window,SW_RESTORE);
    SetForegroundWindow(window);
}
inline void logCapsuleTrace(ui::CapsuleTrace* trace,std::wstring_view surface,std::wstring_view reason) {
    if(trace){
        const auto report=trace->finish(ticks(),reason,surface);
        if(!report.empty())log(report);
    }
}
// Helpers shared by App implementation files.
template<class Paint>
void bufferedPaint(HDC target,const RECT& dirty,Paint paint) {
    if(IsRectEmpty(&dirty))return;
    HDC bufferDc{};
    const auto buffer=BeginBufferedPaint(target,&dirty,BPBF_COMPATIBLEBITMAP,nullptr,&bufferDc);
    if(!buffer){paint(target);return;}
    paint(bufferDc);
    EndBufferedPaint(buffer,TRUE);
}
inline constexpr int mediaSliderMax=1000;
inline int mediaSliderValue(long long position,long long length) {
    return length>0?static_cast<int>(std::lround(mediaSliderMax*(static_cast<double>(position)/length))):0;
}
inline RECT symbolAt(int x,int y,int s) {return {x,y,x+s,y+s};}
// The line of a slider inside its control, inset by pad at both ends.
inline RECT sliderTrack(RECT area,int pad,int line) {
    const int middle=height(area)/2;
    return {pad,middle-line/2,area.right-pad,middle+line/2+1};
}
inline Glyph networkGlyph(const RadioStatus& radio) {return radio.usesEthernet()?Glyph::ethernet:Glyph::wifi;}
bool composingLauncherText(HWND edit); // Whether an input method is still composing in it.
// Passes the start or the end of a composition on to a field that draws its own cue, and draws the empty field
// again: the input method shows its text in a window over the field, and the cue must not stand out beside it.
LRESULT composeOverCue(HWND edit,UINT message,WPARAM w,LPARAM l);
inline void surfaceText(HDC dc,std::wstring_view text,RECT area,HFONT font,COLORREF color) {
    ui::label(dc,text,area,font,color,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
}
static_assert(ui::settingsNavOrder.size()==std::tuple_size_v<std::remove_cvref_t<decltype(pageGlyphs)>>,
    "every settings page has a place in the sidebar");
class ControlMoves;
inline bool containsText(std::wstring_view text,std::wstring_view needle) {
    return FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text.data(),
        static_cast<int>(text.size()),needle.data(),static_cast<int>(needle.size()),nullptr,nullptr,nullptr,0)>=0;
}
// The typed text itself is always searched; a well-known abbreviation such as "vscode" adds the full names.
inline bool matchesSearch(std::wstring_view text,const std::wstring& query) {
    if(query.empty()||containsText(text,query))return true;
    for(const auto term:abbreviationTerms(query))if(containsText(text,term))return true;
    return false;
}
class App {
public:
    Config cfg;
    LayoutMode activeLayout{};
    SceneSwitch scene; // Decides activeLayout.
    bool onBattery{},presenting{};
    ULONGLONG presentingRead{};
    void readPowerSource();
    std::wstring sceneName(LayoutMode mode) const;
    void sceneChanged();
    void chooseScene(LayoutMode mode);
    // The displays that are connected now, as topologyKey() tells them; empty until they were read.
    std::wstring topologyNow;
    ULONGLONG topologySince{};
    bool keepsTopology() const { return cfg.autoTopologyRestore&&!safe&&!exercise&&reviewAssets.empty(); }
    bool followTopology();
    void settleTopology();
    HWND layoutForeground{};
    DWORD layoutForegroundPid{};
    bool layoutAppRead{};
    std::wstring layoutForegroundExe;
    bool dockAlways() const { return cfg.dockAlways&&!layoutProfile(activeLayout).autoDock; }
    void updateLayoutProfile(HWND foreground);
    std::wstring uiText(std::wstring_view text) const {
        return std::wstring(cfg.englishInterface?uiEnglish(text):text);
    }
    bool safe{},noTaskbar{},exercise{},showSettings{},inspection{},softMaterial{},notificationProbe{},traceCapsule{};
    bool firstRunSetup{};
    // Set by the command line and the settings load, for the health check of an update.
    std::wstring healthToken;
    StartPriority* startPriority{}; // Of wWinMain, which outlives this: raised until startedDue.
    bool settingsDamaged{};
    SettingsSave settingsSave;
    std::wstring testVideo,gameRule,testCity,initialRoute,reviewAssets;
    int run();
    static LRESULT CALLBACK callback(HWND window,UINT msg,WPARAM w,LPARAM l);
    ~App();
private:
    HWND bar{},dropdown{},dock{},dockIndicator{},reservedWindow{},dockReservedWindow{},tool{},preview{},list{},find{},toolList{},slider{},gameEdit{},ruleEdit{},cityEdit{},pluginFilterEdit{};
    HWND storeWindow{},storeManage{},storeClose{},storeSearchEdit{}; // The store, its header and the box of its page.
    // Room in the work area for the expanded Dock (app/dock/dock_space.h).
    DockState dockPresence{DockState::hidden};
    SettledChange dockSpace;
    AppBarState topArea,dockArea; // The app bars of the top bar and of the Dock.
    const RECT& dockReserved{dockArea.approved()};
    RECT dockIndicatorBounds{};
    bool dockRegistered{},dockSpaceFailed{};
    bool dynamicDockSpace() const { return cfg.dockWorkArea&&!safe&&!dockSpaceFailed&&!layoutProfile(activeLayout).hideDock; }
    void updateDockSpace();
    void applyDockSpace();
    void reserveDock();
    void unreserveDock();
    LONG dockEdge() const;
    void layoutDockIndicator();
    HPOWERNOTIFY displayNotice{},savingNotice{},energyNotice{};
    HWND dropdownHover{};
    Tooltip dockTip,trayTip;
    std::array<AdditionalClock,2> additionalClocks;
    bool refreshAdditionalClocks();
    int additionalClockCount() const;
    void updateCalendarClocks();
    ui::GlassSurface barSurface,dropdownSurface,dockSurface,toolSurface,storeSurface;
    // The settings window's previous look, kept above it while it redraws and then faded out or removed.
    ui::Crossfade toolFade;
    unsigned long long toolFadeStart{};
    int toolFadeLength{};
    bool toolFadePending{};
    void beginToolFade(int duration,const RECT& area={}); // An empty area is the whole window.
    void startToolFade();
    void animateToolFade();
    void endToolFade();
    COLORREF wallpaperTint{CLR_INVALID},albumTint{CLR_INVALID};
    // The accent while album art lends it its colour (panels/media.cpp). albumAccent: of the art that is loaded, none
    // for a picture without colour. ambientAccent: what the dark and the light theme use in place of their accent,
    // readable on their surfaces; CLR_INVALID while the accent is that of the settings. ambientFollows: the change
    // under way, or the last one, goes to the colour of the art. ambientFloor: the contrast kept on the way.
    std::optional<ui::Rgb> albumAccent;
    ui::AmbientColorTransition ambient;
    std::array<COLORREF,2> ambientAccent{CLR_INVALID,CLR_INVALID};
    bool ambientShown{},ambientFollows{};
    double ambientFloor{4.5};
    bool ambientWanted() const { return cfg.ambientMedia&&!contrast&&albumAccent&&snapshot.media.playing; }
    double ambientClock() const;
    bool aimAmbientAccent(bool animate);
    void showAmbientAccent();
    // After the art, the playback, the setting or the colours it starts from have changed.
    void updateAmbientAccent(bool animate=true);
    void animateAmbient();
    void ambientSettled();
    // Where the accent is going. Plugins are told this and never a colour on the way.
    COLORREF settledAccent() const;
    std::wstring wallpaperSample;
    void refreshWallpaperTint();
    ui::Material materialFor(bool soft=false, bool media=false,float density=0) const;
    void syncSurface(HWND target);
    bool tracksButtonHover(HWND target) const;
    void placeTip(Tooltip& tip,int centerX,int y,int maxWidth);
    void hideTip(Tooltip& tip);
    void syncTip(Tooltip& tip);
    int currentBarRadius() const;
    HFONT hero{},mono{};
    HWND previewImage{};
    std::vector<DockPreviewTile> previewTiles;
    HMONITOR monitor{};
    MONITORINFO screen{sizeof(screen)};
    bool readingDisplays{};
    std::vector<std::pair<std::wstring,std::wstring>> shellDisplays() const;
    RECT dockRect{};
    HFONT font{},bold{},heading{},smallFont{};
    HFONT editFont{}; // font for the text of EDIT controls, which GDI draws (ui::createInputFont).
    HFONT batteryFont{}; // The number on the battery mark of the control centre.
    HFONT plainHeading{}; // The size of heading at the normal weight, for the titles of the control centre.
    HFONT headline{}; // Over a group of settings or a section of a list.
    HBRUSH baseBrush{},cardBrush{},clearBrush{};
    COLORREF paintKey{ui::clearInk};
    unsigned dpi{96},taskbarCreated{};
    Recovery recovery;
    TaskbarRestore trayRestore;
    RestoredSpace restoredSpace;
    bool peekAfterRestore{},trayRestoreSoon{};
    TaskbarRestore::Status restoreNote{}; // What the recovery page shows.
    WindowTracker tracker;
    Metrics metrics;
    SystemTelemetry telemetry;
    ControlPage controlPage{ControlPage::overview};
    ControlPage requestedControlPage{ControlPage::overview};
    std::shared_ptr<AsyncSurface> async;
    RadioStatus radio;
    std::vector<Notice> visibleNotices;
    NoticeMode shownNoticeMode{};
    std::optional<std::uint64_t> noticeDismissedAt; // Also when a card moved under the pointer.
    // Notices up to noticeSeen have been in the list; the open panel tells those after noticeFreshAfter apart.
    long long noticeSeen{noticeNow100ns()},noticeFreshAfter{};
    NoticePane noticePane;
    std::shared_ptr<NoticeIcons> noticeIcons{std::make_shared<NoticeIcons>()};
    std::vector<AppItem> recentApps;
    std::wstring latestSearch;
    // Typing in the launcher turns the same window into a small search window until the text is gone. results
    // are the rows of the search, visibleGrid the items that the tiles of the list show.
    bool appSearch{};
    UINT launcherDpi{}; // Of the display with the launcher or the search window, which may not be the bar's.
    std::array<HFONT,5> launcherFonts{};
    UINT launcherScale() const { return scaledDpi(launcherDpi?launcherDpi:dpi,cfg.uiScale); }
    int lp(int value) const { return dip(value,launcherScale()); }
    HFONT launcherFont(HFONT normal) const;
    void updateLauncherFonts();
    void releaseLauncherFonts();
    void launcherDpiChanged(UINT next,RECT bounds);
    RECT browserBounds{}; // Where the launcher stands again after a search.
    std::vector<AppItem> visibleGrid;
    bool searchVisible() const { return toolType==Tool::search||appSearch; }
    bool globalSearch() const {
        return toolType==Tool::search||(gridFolders.empty()&&gridFilter==launcher::Filter::all);
    }
    void beginAppSearch();
    void endAppSearch();
    void buildSearchField();
    void buildSearchList();
    void positionLauncherHeader();
    void positionSearchResults();
    void resizeLauncher(RECT bounds);
    void drawSearchRow(const DRAWITEMSTRUCT& item);
    static LRESULT CALLBACK searchListSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    int searchHover{-1};
    std::optional<std::chrono::steady_clock::time_point> searchReveal;
    double searchRevealAmount{1.};
    void animateSearchReveal();
    void drawLauncherIcon(HDC dc, const AppItem& item, RECT area);
    void collectGridMatches(const std::wstring& query);
    int gridRecentColumns() const;
    void openGridFolder(const AppItem& item);
    bool searchSelectionExplicit{};
    bool filePending{},fileUnavailable{},indexReady{},toolClosing{};
    ULONGLONG toolStart{};
    BYTE toolAlphaFrom{}; // Of the settings window when it began to open or to close.
    BYTE toolAlpha() const;
    RECT toolFinal{};
    struct DockUiState {
        // Rising and sinking run on the frame clock of App::animate(); nothing here means that it is at rest.
        std::optional<std::chrono::steady_clock::time_point> moveStarted;
        double offset{},from{},to{};
        std::vector<double> magnification, magnificationFrom;
        ULONGLONG magnificationStarted{};
        // A reorder slides every button from its old place: start distances in slots, per button.
        std::vector<double> slide;
        ULONGLONG slideStarted{};
        int slot{};
        // While an app is dragged: the buttons in between make way (distance in slots, per button), and the
        // dragged one follows the pointer (its place in slots).
        std::vector<double> shift;
        std::vector<std::wstring> order; // The order of apps that are not pinned, as just chosen by a drag.
        double dragPos{};
        int dragGrab{};
        bool dragVisual{};
        ULONGLONG dragFrame{};
        int lifted{-1}; // The button that was raised above the others by a drag; it paints what it covers.
        int hovered{-1};
        ULONGLONG previewDue{};
        POINT previewFrom{},previewReach{}; // Where the pointer left the icon of the preview, and was last seen.
        ULONGLONG previewReachAt{};
        RECT previewHeld{}; // The area of the preview before it shrank under the pointer.
        int dragItem{-1};
        POINT dragOrigin{};
        bool dragActive{};
        ULONGLONG edgeSince{},insideAt{},visibleUntil{};
        UINT edgePace{}; // Of edgeTimer; 0 while it does not run.
        bool shown{},overlap{},forced{},menuOpen{};
    } dockUi;
    HWND dockForeground{};
    // The windows the open preview was made for, including any that could not be captured.
    std::vector<HWND> previewWindows;
    std::unique_ptr<Services> services;
    bool noticePolling{};
    NoticeArrival bannerArrival; // pending until the banner is painted once
    LatencyWindow noticeLatency;
    std::unique_ptr<Wallpaper> wallpaper;
    std::unique_ptr<Weather> weather;
    std::unique_ptr<Thumbnails> thumbs;
    int galleryChoice{-1};
    std::vector<HWND> galleryButtons;
    void galleryGrid();
    void refreshGalleryIcons();
    WidgetHost widgets;
    // Exists only once a plugin has been turned on; its thread runs them.
    std::unique_ptr<PluginManager> plugins;
    // The window last looked up for events:window, so that its program is read once.
    HWND pluginForegroundWindow{};
    DWORD pluginForegroundPid{};
    std::wstring pluginForegroundApp;
    std::vector<PluginStatus> pluginSeen; // What was last reported, so that a failure is logged once.
    std::vector<std::wstring> pluginRows; // Ids listed on the plugin page, in the order of their toggles.
    std::vector<bool> pluginRowListed; // Beside pluginRows: a folder gave the manifest when the page was made.
    std::wstring pluginEditId;
    std::wstring pluginDetailId;                     // The listed plugin whose information and preview are open.
    std::vector<std::wstring> pluginPermissionRows;  // Its permissions, in the order of their toggles.
    std::optional<ViewNode> pluginSample;            // Its preview, once read.
    HWND pluginSampleWindow{};                       // Where that is drawn. It takes no input.
    std::wstring pluginEditWidget; // Empty while editing the settings of the plugin itself.
    std::vector<std::pair<std::wstring,std::wstring>> pluginWidgetRows; // Plugin and widget of each listed one.
    std::optional<PluginSettings> pluginEditDefinition;
    std::wstring pluginFilter; // Narrows the plugin page to matching names and ids.
    // What stands in its box once something was typed there: it need not be applied yet, and the page can be built
    // again, as after a question, before it is.
    std::optional<std::wstring> pluginFilterDraft;
    // Adding from a package file and removing (app/tool/plugin_packages.cpp). Neither turns a plugin on.
    void restorePlugins(); // At start-up: folders an interrupted update had moved aside.
    void addPluginPackage();
    void askForPackage(std::shared_ptr<PluginPackage> package,std::wstring_view before={});
    void removePlugin(const std::wstring& id);
    PluginPackageWork packageWork;
    std::wstring packageWorkNote; // What it is doing, on the plugin page; empty when nothing.
    std::wstring packageChanging; // The plugin whose folder it is replacing or removing.
    // pill: the few words for the pill of the top bar while it runs. Empty for work that only tidies up.
    void startPackageWork(std::wstring note,std::wstring pill,PluginPackageWork::Work work);
    void notePackageWork(std::wstring note);
    std::wstring packageNote() const;
    void packageWorkAnswered();
    bool packageWorkBusy(HWND owner={}); // Tells the user, too: over owner, or else over pluginDialogOwner().
    // The store and the page of the installed plugins can both be on screen, and either can start what the other
    // shows as well.
    bool pluginSettingsOpen() const;  // The settings, on the page of the installed plugins.
    HWND pluginDialogOwner() const;   // The window that a question or a message about a plugin belongs to.
    int askPlugin(HWND owner,const std::wstring& text,UINT flags); // A message box that holds both of them.
    int pluginAsking{};               // How many of those are open.
    HWND pluginAskOwner{};            // The owner of the question currently open, so raising the held window focuses it.
    bool fetchFromStore{};            // What is being fetched, or was last, was asked for in the store.
    bool storeStale{};                // The store still shows the list or the files from before.
    std::vector<std::wstring> storeShownPlugins; // cfg.plugins as the store last built it.
    // The list of published plugins, in the store and beside the installed ones (app/tool/plugin_gallery_page.cpp).
    // galleryWork reads the list and the sizes; a listed plugin is fetched on packageWork and then confirmed like a picked file.
    PluginPackageWork galleryWork;
    PluginGalleryState gallery;
    bool galleryAvailable() const; // Not in safe mode or a review run.
    bool galleryOffered() const; // And there is a list to show: without it only the installed plugins.
    void clearPackageLines(); // Takes the rows about a fetch or a change of files out, without a rebuild.
    void requestGalleryList(PluginGalleryFetch::List list);
    void startGalleryList();
    void galleryWorkAnswered();
    void leaveGallery(); // Stops what is being fetched and forgets what was shown.
    void leaveStore();          // The store closes. What the page of the installed plugins uses stays, if that is open.
    void leavePluginSettings(); // That page closes, and in turn what the store uses stays.
    void stopPluginFetch();     // After the state of the gallery has given it up.
    PluginInstalledMap installedPlugins() const;
    PluginInstalledMap installedPlugins(const std::vector<PluginManifestResult>& found) const;
    void keepPluginFocus(int fallback); // After a rebuild that took the pressed button away.
    void keepStoreFocus(int fallback);  // The same in the store.
    std::wstring pluginSizeLine(const std::wstring& id) const;
    void showPluginSizes(); // Without building the page again.
    std::wstring listedVersion(const std::wstring& id) const;
    void getListedPlugin(const std::wstring& id,const std::wstring& version,bool fromStore);
    bool handlePluginGallery(int id);
    // A repository that the user names: what its latest release has, and one package of it. Both on packageWork.
    void checkGitHubRelease();
    void getGitHubAsset(size_t at);
    void startPluginFetch(const std::wstring& what,std::wstring note,std::wstring pill,PluginPackageWork::Work work,
        bool fromStore);
    HWND pluginSearchBox() const; // The box of the store: its search, or the one for a repository.
    void pluginFilesChanged();
    void refreshPluginPage();
    void showGalleryNotice(); // Only what the store says about the list.
    bool pluginPageStale{}; // The plugin page still lists the files from before.
    bool settingsOpen() const; // On screen and not leaving it.
    void closePluginEditor(const std::wstring& id);
    // The window of the plugin store (app/tool/store_window.cpp). It is one of its own, beside the settings, and its
    // page is made of the same rows.
    enum class StoreTab { catalog, direct }; // The list, or a repository that the user names.
    StoreTab storeTab{StoreTab::catalog};
    SettingsPane storeBody;
    std::vector<SettingsRow> storeRows;
    SIZE storeSize{}; // In DIPs, once the user has resized it.
    bool storeResizing{},storeBuilding{},storeHeaderRule{};
    // Arriving or leaving, as toolStart, toolClosing and toolAlphaFrom for the settings.
    ULONGLONG storeStart{};
    bool storeClosing{};
    BYTE storeAlphaFrom{};
    BYTE storeAlpha() const;
    bool storeOpen() const; // On screen and not leaving it.
    void showPluginStore(); // Without a list to show, the installed plugins in the settings instead.
    void closeStore();
    void storeDestroyed();
    void animateStore();
    RECT storePlacement() const;
    void fitStore();
    bool buildStore();           // The controls of a new window.
    void buildStorePage();       // The rows of its page (app/tool/settings_pane.cpp).
    void rebuildStore(int slideFrom=-1,bool keepScroll=false); // Around its box. slideFrom: the tab from which the selection slides.
    void refreshStoreWindow();   // As refreshPluginPage().
    void remakeStore();          // After the fonts, the scale or the language have changed.
    void showStoreTab(StoreTab tab);
    void syncStoreTab();         // Tells the state of the gallery what the window shows.
    void layoutStoreWindow();
    void updateStoreHeaderRule();
    void drawStoreWindow(HDC dc,RECT rect);
    void storeCommand(int id,int event);
    bool handleStoreInput(const MSG& msg);
    std::optional<LRESULT> storeMessage(UINT msg,WPARAM w,LPARAM l); // None: as for any window.
    void syncPlugins();
    void sendPluginMedia();
    void sendPluginPower();   // For events:power, at start and when Windows reports a change.
    void sendPluginDisplay(); // For events:display.
    void sendPluginWeather(); // For events:weather: what the application holds, never a request of its own.
    void sendPluginApps();    // For events:apps; only while a running plugin asks for it.
    // Windows is asked to report network changes only while a running plugin declares events:network.
    void watchPluginNetwork();
    void sendPluginNetwork();
    HANDLE pluginNetworkWatch{};
    uint64_t pluginResumes{}; // Returns from sleep since start.
    void sendPluginForeground(); // Only while a running plugin asks for it.
    // Quick actions of the enabled plugins, for the panels that offer them. Neither call waits for a plugin;
    // a change arrives as pluginsChanged().
    std::vector<PluginQuickAction> pluginQuickActions() const;
    void runPluginQuickAction(const std::wstring& plugin,const std::wstring& action);
    void pluginsChanged();
    // A widget of a plugin on the desktop. app/panels/plugin_widgets.cpp.
    struct DeskWidget {
        std::wstring plugin,widget,name;       // Without a plugin: stands in for the built-in widget of this id.
        bool builtIn() const { return plugin.empty(); }
        HWND window{};
        std::shared_ptr<const ViewNode> shown; // What view was copied from.
        ViewNode view;                         // Shows the user's input until the plugin draws again.
        ViewLayout layout;                     // Points into view.
        std::wstring message;                  // Shown instead of the view: loading, or why it stopped.
        std::wstring hover,pressed;            // Ids of the parts under the pointer and being pressed.
        ViewDrafts drafts;                     // Typed in its fields and not entered yet.
        std::wstring wanted;                   // The field pressed last, until openWidgetFieldLater arrives.
        uint64_t generation{},sent{},reflected{}; // The process, the last input given it and the one drawn.
        bool moving{},sizing{};                // Being dragged while the widgets are arranged.
        POINT dragFrom{};                      // Where the drag began, on screen.
        RECT dragBox{};                        // Where the window was then.
        UINT dragScale{};                      // And the scale it was drawn at.
        bool dragged{};                        // The pointer has moved since.
        UINT dpi{};                            // Of its display when that is another than the primary one; else 0.
        UINT placedDpi{};                      // Of the display it was last placed on, the primary one included.
        RECT placedWork{};                     // That display's work area then, which its place is counted from.
        PluginWidgetRequest request;           // What the plugin is asked for while the widget can be seen.
        bool undeclared{};                     // Placed while no declaration of it could be read.
        bool hidden{};                         // It cannot be: nothing is asked for.
        HWND coveredBy{};                      // While hidden: the window that is why; null for the desktop as a whole.
        HWND seenUnder{};                      // The window it was taken to be behind when the pointer reached it.
        std::wstring stackId;                  // The stack it is in front of, and
        WidgetStackInfo stack;                 // which of how many it is there.
        bool over{};                           // The pointer is on it: the marks of the stack are shown.
        bool shielded{};                       // The privacy shield hides what it shows, as syncWidgetShield() left it.
    };
    std::vector<std::unique_ptr<DeskWidget>> deskWidgets;
    // Widgets that lie on top of each other (desktop/widget_stack_group.h). Those behind have no window on screen, are not
    // drawn and their plugins are not asked for them. app/panels/plugin_widgets.cpp.
    std::vector<std::unique_ptr<DeskWidget>> deskBehind; // Those of plugins. They keep their last view for their return.
    struct StackMember {
        std::wstring plugin,widget;            // As in DeskWidget.
        std::wstring stackId;
        int stackOrder{};
        bool stackActive{true};
        bool operator==(const StackMember&) const=default;
    };
    using StackMembers=std::vector<StackMember>;
    using WidgetKey=std::pair<std::wstring,std::wstring>; // The plugin, if any, and the widget.
    StackMembers stackMembers() const;         // Every widget that can be shown now, in the draft while arranging.
    static bool behindInStack(const StackMembers& members,const std::wstring& plugin,const std::wstring& widget);
    static void restBehind(DeskWidget& widget);
    static void noteStack(DeskWidget& widget,const StackMembers& members);
    void keepStackMembers(const StackMembers& before,const StackMembers& after); // In the settings, or the draft.
    void tidyStacks();                         // Of the settings: one that is left alone in a stack leaves it.
    void cycleWidgetStack(const std::wstring& stackId,int by);
    void turnStackWheel(HWND window,int delta);
    void paintStackDots(HDC dc,const RECT& area,const WidgetStackInfo& stack,UINT scale) const;
    std::optional<StackMembers> stacksShown;   // As updateWidgets() showed them; empty before its first time.
    std::wstring stackCycled;                  // Its marks are shown for a moment.
    int stackWheel{};                          // What is left of a notch.
    // The built-in widgets let the pointer through to the desktop. One in front of a stack has a clear window over it, for
    // the wheel, the marks and the clicks on them.
    struct StackCover {
        std::wstring stackId;
        HWND window{};
        RECT box{};
        UINT dpi{};
        WidgetStackInfo stack;
        bool over{};
        bool marked{};                         // As it was drawn.
        ULONGLONG retry{};
    };
    std::vector<std::unique_ptr<StackCover>> stackCovers;
    void syncStackCovers(const StackMembers& members);
    void dropStackCovers();
    void paintStackCover(StackCover& cover);
    static LRESULT CALLBACK stackCoverProc(HWND,UINT,WPARAM,LPARAM);
    // While arranging. app/panels/plugin_widget_edit.cpp.
    WidgetKey stackDrop;                       // What the dragged one would be put on, if it were let go now.
    WidgetKey stackDropUnder(const DeskWidget& dragged) const;
    void markStackDrop(const WidgetKey& target);
    bool stackOnto(const WidgetKey& moved,const WidgetKey& onto); // Only in the draft, as the next three.
    void leaveWidgetStack(const WidgetKey& leaving);
    void showStacksArranged(const WidgetKey& select); // After any of those.
    void stackOnNearest();                     // The selected one, as one step. So is the next.
    void dissolveWidgetStack();
    WidgetKey nearestOther() const;            // To the selected one.
    // The installed manifests, read once and again when the plugins are reloaded or their choice changes.
    std::optional<std::vector<PluginManifestResult>> deskPlugins;
    // Arranging: the widgets come above the windows and are dragged and resized instead of used.
    // app/panels/plugin_widget_edit.cpp.
    HWND widgetToolbar{};                  // Set while arranging.
    HWND widgetPanel{};                    // The looks and the numbers of the selected widget. app/panels/widget_panel.cpp.
    // The places being tried out. The settings keep the old ones until they are confirmed.
    struct WidgetDraft : PluginWidgetPlacement {
        bool automatic{};                  // Of a built-in one, as these.
        int corner{};
        BuiltInWidget kind{};
        std::wstring size;                 // Its name, as in the settings. So is the style, which those of plugins have too.
        int opacity{94};
        bool kept{};                       // It is in the settings, and not only tried out.
        bool shownThere{};                 // And whether it was shown there.
        WidgetLook look() const { return widgetStyleNamed(style); }
        WidgetSize sized() const { return widgetSizeNamed(size); }
        bool operator==(const WidgetDraft&) const=default;
    };
    std::vector<WidgetDraft> widgetDraft;
    void adoptStackPlace(WidgetDraft& draft,const WidgetDraft& front,bool sized) const; // The place, and nearly the size.
    void followStack(const WidgetDraft& front,bool sized); // Those behind one that was moved or sized.
    void sizeBuiltInDraft(WidgetDraft& draft,WidgetSize size) const;
    void measureBuiltInDraft(WidgetDraft& draft) const; // Its width and height from the size it has.
    void takeInWidgets();                  // Those of the settings that the draft does not have yet.
    void draftBuiltInWidgets();            // Puts the automatic ones in their corners.
    std::vector<PluginWidgetPlacement> arrangedPluginWidgets() const; // As the settings have them, but shown as in the draft.
    std::vector<PluginWidgetPlacement> shownDrafts() const;
    WidgetDraft* draftNamed(const std::wstring& plugin,const std::wstring& widget);
    void showWidgetDraft(const std::wstring& plugin,const std::wstring& widget,bool shown); // As one step.
    bool roomForWidget(bool builtIn) const;
    void addBuiltInWidget(BuiltInWidget kind);
    void addPluginWidget(const std::wstring& plugin,const std::wstring& widget);
    void duplicateWidget();                // The selected one, when it is a built-in one.
    void removeWidget();                   // The selected one, until undone or the arranging is cancelled.
    std::wstring freeDraftId(BuiltInWidget kind) const;
    struct AddableWidget { std::wstring plugin,widget,name; };
    std::vector<AddableWidget> addableWidgets(); // Those of plugins that are on and not on the desktop.
    std::vector<AddableWidget> widgetOffers;     // As the panel lists them.
    void syncBuiltInStandIns(std::vector<std::unique_ptr<DeskWidget>>& next,HWND owner);
    void paintBuiltInStandIn(DeskWidget& widget);
    bool arrangingOff() const;             // Where nothing may be arranged.
    size_t widgetSelected{};               // The one the keys move.
    WidgetHistory widgetHistory;           // Undo and redo, kept only while arranging.
    WidgetPlaces widgetDragBefore;         // The places when the drag began.
    std::vector<HWND> widgetGuides;        // Thin windows that show what the arranged widget lines up with.
    void startWidgetArrange();
    void finishWidgetArrange(bool keep);
    void resetWidgetPlaces();
    bool widgetArrangeKey(const MSG& msg);
    bool widgetArrangeCommand(const MSG& msg);
    LRESULT arrangeDeskWidget(DeskWidget& widget,HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    void dragDeskWidget(DeskWidget& widget,POINT cursor);
    void arrangeWidgetAt(DeskWidget& widget,const std::wstring& monitor,const RECT& wanted,bool sizing,bool loose,
        WidgetAxes axes={});
    void endWidgetDrag(DeskWidget& widget);
    void endWidgetDrags();
    WidgetPlaces widgetPlaces() const;     // Of the draft.
    void placeWidgetDrafts();              // All of them, after more than one changed.
    void changeWidgetDraft(const std::function<void(WidgetDraft&)>& change,const std::wstring& run={}); // Of the selected one, as one step.
    int widgetPanelPage{};                 // The tab of the panel that was used last.
    bool widgetHasSettings();
    const PluginWidget* selectedDeclaration(); // Of a plugin's widget, while its manifest can be read.
    void openWidgetSettings();
    RECT widgetFieldFace(int which);
    void commitWidgetField(int which,int by);
    void commitWidgetFields();             // Whatever was typed and not taken yet.
    void putWidget(DeskWidget& widget,const std::wstring& monitor,POINT to,WidgetAxes axes,const std::wstring& run={});
    void alignWidget(int edge);
    void moveWidgetToNextDisplay();
    // Where a widget can go, by the path its place is saved with: the display of the bar first, which has none.
    std::vector<std::pair<std::wstring,std::wstring>> widgetScreens; // And their names, while the panel is open.
    std::wstring widgetHome;               // The path of the first, which a place may have been saved with, too.
    void readWidgetScreens();
    size_t widgetScreenOf(const WidgetDraft& draft) const;
    void selectWidget(size_t which);
    DeskWidget* selectedWidget() { return widgetSelected<deskWidgets.size()?deskWidgets[widgetSelected].get():nullptr; }
    void toggleWidgetPanel();
    void updateWidgetPanel();              // After the selection or what it shows changed.
    void layoutWidgetPanel();
    bool widgetPanelKey(const MSG& msg);
    void drawWidgetPanelButton(const DRAWITEMSTRUCT& item);
    void drawWidgetSample(HDC dc,const RECT& area,const WidgetDraft& draft);
    static LRESULT CALLBACK widgetPanelProc(HWND,UINT,WPARAM,LPARAM);
    void stepWidgetHistory(bool redo);
    void layoutWidgetToolbar();
    void updateWidgetHistoryButtons();
    void showWidgetGuides(const RECT& work,UINT scale,const std::vector<LONG>& columns,const std::vector<LONG>& rows);
    void hideWidgetGuides();
    void closeWidgetArrangeParts();        // The lines and the history.
    static LRESULT CALLBACK widgetGuideProc(HWND,UINT,WPARAM,LPARAM);
    void paintArrangeMarks(const DeskWidget& widget,HDC dc,const RECT& client) const;
    WidgetDraft* draftOf(const DeskWidget& widget);
    const PluginWidgetPlacement& shownPlacement(const PluginWidgetPlacement& placed) const;
    POINT defaultWidgetSpot(SIZE size,const std::vector<PluginWidgetPlacement>& others) const;
    static LRESULT CALLBACK widgetToolbarProc(HWND,UINT,WPARAM,LPARAM);
    void syncDeskWidgets();   // Which are on screen and where, after a change of settings, display or cover.
    void updateDeskWidgets(); // Their views, after the plugins changed.
    // The privacy shield on the widgets of plugins (services/privacy_shield.h). One that shows what a person wrote
    // says only that it is hidden and takes no input; a stack can still be turned. It is asked each time a widget is
    // drawn or pressed. syncWidgetShield() goes after everything that may switch the shield, since
    // showPrivacyShield() does not: it draws them again, names them for screen readers and lets go of what was
    // open or pressed. A change of the scene comes to it through syncDeskWidgets().
    bool widgetShieldOn() const;
    bool deskWidgetShielded(const DeskWidget& widget) const;
    void syncWidgetShield();
    std::wstring deskWidgetTitle(const DeskWidget& widget) const; // Of its window: the name, and that it is hidden.
    void useDeskWidget(DeskWidget& widget); // Whether it takes the pointer or lets it through to the desktop.
    // A widget that a maximized or full-screen window hides is not asked for. checkDeskCover() is for a change of
    // the windows: it moves and draws nothing.
    bool markDeskWidget(DeskWidget& widget); // Sets whether it is hidden; true when that changed.
    void deskWidgetSeen(DeskWidget& widget); // The pointer reached one that was taken to be hidden.
    std::vector<HWND> namedCovers;           // Windows the log has named for hiding a widget.
    void checkDeskCover();
    void requestDeskWidgets();
    void paceDeskWidgets(); // Fewer drawings while Windows saves battery, unless the settings say not to.
    void closeDeskWidgets();
    void placeDeskWidget(DeskWidget& widget,const PluginWidgetPlacement& placed,HWND owner);
    void layoutDeskWidget(DeskWidget& widget);
    void layoutDeskWidgets(); // All of them, after display() has made the fonts again.
    // Widgets on displays of another scale are measured and drawn with that scale. app/panels/plugin_widgets.cpp.
    struct DeskFonts {                     // The fonts of one such scale, made like those of the primary display.
        static constexpr size_t count=12;
        UINT scale{};
        std::array<LOGFONTW,count> from{}; // The primary display's, to tell when they have changed.
        std::array<HFONT,count> fonts{};
        DeskFonts()=default;
        DeskFonts(const DeskFonts&)=delete;
        DeskFonts& operator=(const DeskFonts&)=delete;
        ~DeskFonts(){for(const auto handle:fonts)if(handle)DeleteObject(handle);}
    };
    struct DeskFontSlot { HFONT App::*font; int size; }; // The member that holds it, and its height in DIP.
    std::array<DeskFontSlot,DeskFonts::count> deskFontTable() const;
    std::vector<std::unique_ptr<DeskFonts>> deskFonts;
    const DeskFonts& fontsForDisplay(UINT monitorDpi);
    void dropUnusedDeskFonts();
    // While one exists, p() and the fonts are those of the widget's display. It does nothing for the primary
    // one. Only around measuring, drawing and hit testing: nothing that waits for a message may run meanwhile.
    class DeskScale {
    public:
        DeskScale(App& app,const DeskWidget& widget);
        ~DeskScale();
        DeskScale(const DeskScale&)=delete;
        DeskScale& operator=(const DeskScale&)=delete;
    private:
        App& app;
        UINT dpi{};
        std::array<HFONT,DeskFonts::count> fonts{};
        bool swapped{};
    };
    // The dots per inch a widget is drawn at, the interface scale included; 0 stands for the primary display.
    UINT deskScale(UINT monitorDpi) const { return scaledDpi(monitorDpi?monitorDpi:dpi,cfg.uiScale); }
    WidgetDisplayChange widgetDisplayChange; // Set while a new placement for other displays is on its way.
    void queueDeskPlacement(HWND window);
    void deskWorkAreaChanged(const DeskWidget& widget);
    void replaceDeskWidgets(HWND window);
    void paintDeskWidget(DeskWidget& widget,HDC dc,const RECT& client);
    static LRESULT CALLBACK deskWidgetProc(HWND,UINT,WPARAM,LPARAM);
    LRESULT deskWidgetMessage(DeskWidget& widget,HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    // Hands an input to the plugin, after the text of a live field of the widget that still waits. False when it is
    // not taken; the widget then shows what the plugin drew last.
    bool giveDeskWidget(DeskWidget& widget,PluginPanelInput input);
    // Fields of a plugin's view (app/panels/plugin_field.cpp). The window over a field of a widget is open while the
    // user types in it; a panel has the controls in its view.
    struct WidgetField {
        HWND window{},edit{};
        DeskWidget* widget{};                  // Its window closes this one before it goes.
        std::wstring id;
        HWND previous{};                       // The window that had the keyboard before.
        std::wstring opened;                   // What the field held then, for Esc.
        LiveTyping live;                       // What the plugin has not been told of a live field.
        HFONT font{};                          // Of the control alone, so that none it still uses is deleted.
        bool typed{};
        bool filling{};                        // The text is being set by the app and not typed.
    } widgetField;
    void openWidgetField(DeskWidget& widget,ViewNode node); // A copy: closing the one before may replace the view.
    void placeWidgetField();
    // Where the window goes, on screen, and what it looks like at the scale of the widget's display. Nothing when the
    // field is gone or out of sight.
    struct WidgetFieldPlace { RECT face{},line{}; int radius{}; LOGFONTW font{}; };
    std::optional<WidgetFieldPlace> widgetFieldPlace();
    void closeWidgetField();
    void finishWidgetField(bool enter);
    bool widgetFieldKey(HWND edit,UINT msg,WPARAM w,LPARAM l);
    static LRESULT CALLBACK widgetFieldProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    LRESULT widgetFieldMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    HWND createField(HWND parent,const ViewNode& node,int id);
    void updateField(HWND edit,const ViewNode& node,HFONT face);
    static std::wstring fieldText(HWND edit);
    // Puts a text of the view into its field; during a composition it waits for settleField(). fieldTyped(): the user
    // changed the text. settleField(): the composition is over, and the field and the view are to hold the same.
    static void showTyped(HWND edit,const std::wstring& text,bool& filling);
    static void fieldTyped(HWND edit);
    std::pair<const ViewNode*,bool*> viewField(HWND edit);
    void settleField(HWND edit);
    // Whether a field of the panel has the keyboard and this point is on a window of an input method, such as its
    // candidates. Pressing there is part of typing.
    bool pressedInputMethod(POINT at) const;
    RECT fieldLine(RECT face) const;
    COLORREF fieldFace(bool enabled) const;
    LRESULT fieldColors(HDC dc,HWND edit) const;
    void drawFieldFace(HDC dc,RECT face,bool enabled,bool focused) const;
    void drawFieldHint(HDC dc,std::wstring_view hint,RECT area,COLORREF ink,COLORREF face) const;
    static LRESULT CALLBACK fieldSkin(HWND edit,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    void drawViewRow(HDC dc,const ViewNode& node,size_t index,RECT area,COLORREF back,bool chosen,bool focused) const;
    // Every part of a laid out view from origin on, as on the desktop. pressed and hover: ids of parts.
    void drawViewLayout(HDC dc,const ViewLayout& layout,POINT origin,std::wstring_view pressed={},
        std::wstring_view hover={});
    void paintPluginSample(HDC dc,const RECT& client);
    int pluginSampleHeight(int width);
    static LRESULT CALLBACK pluginSampleSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    // What each plugin button shows. The buttons are created once a plugin has something to show.
    struct PluginSlot {
        std::wstring plugin; // Empty: unused.
        PluginItem item;
        uint64_t generation{};
        bool operator==(const PluginSlot&) const=default;
    };
    std::array<PluginSlot,pluginBarSlots> pluginSlots;
    std::array<BarItem,pluginBarSlots> pluginButtons;
    std::array<int,pluginBarSlots> pluginSpans{}; // Measured widths at 96 DPI; 0 until measured.
    HFONT pluginIconFont{};
    void updatePluginItems();
    int measurePluginButtons(int total,int maximum);
    void pressPlugin(int slot);
    Forecast forecast;
    HFONT weatherTemperatureFont{};
    int weatherHourOffset{},weatherWheelRemainder{};
    struct WeatherHourSlide {
        double from{},position{};
        std::chrono::steady_clock::time_point started;
    };
    std::optional<WeatherHourSlide> weatherHourSlide;
    std::unique_ptr<WeatherArt> weatherArt;
    std::unique_ptr<WeatherChart> weatherChart;
    ComPtr<IAccPropServices> dropdownAccessibility;
    CatalogWorker<Index> indexWorker;
    Index& index{indexWorker.data()};
    ServiceSnapshot snapshot;
    Panel panel{Panel::closed};
    Panel requestedPanel{Panel::closed};
    struct DropdownVisualState {
        DropdownMotion motion;
        DropdownPose pose;
        RECT bounds{};
        int radius{-1};
        int contentOffset{};
        std::vector<std::pair<HWND,POINT>> restingControls;
    } dropdownVisual;
    int selectedModule{};
    ULONGLONG taskViewAt{};
    int panelModule{};
    std::chrono::year_month calendarMonth;
    bool refreshRadioPanel{}, refreshNoticePanel{};
    bool panelActivated{}; // The open panel has had the foreground.
    Tool toolType{Tool::settings};
    std::array<BarItem,9> barItems;
    BarItem imeIndicator;
    // The right end of the bar while the debug menu is unlocked. Created in the development profile only.
    BarItem debugButton;
    debug::KonamiDetector konami;
    // The animation window of the debug menu plays every movement at this share of its speed; 1 otherwise.
    double motionSpeed{1.0};
    // Milliseconds of movement since start, at motionSpeed.
    ULONGLONG motionSince(ULONGLONG start) const {
        const auto elapsed=ticks()-start;
        return motionSpeed>=1.0?elapsed:static_cast<ULONGLONG>(static_cast<double>(elapsed)*motionSpeed);
    }
    // Frames of the animation loops while the animation window records a replay.
    debug::FrameProbe frameProbe;
    double probeClock() const {
        LARGE_INTEGER now{};
        return motionFrequency&&QueryPerformanceCounter(&now)?1000.0*now.QuadPart/motionFrequency:static_cast<double>(ticks());
    }
    struct FrameScope {
        App& app;
        double start;
        explicit FrameScope(App& owner):app(owner),start(owner.frameProbe.active()?owner.probeClock():0){}
        ~FrameScope(){if(start&&app.frameProbe.active())app.frameProbe.frame(start,app.probeClock()-start);}
        FrameScope(const FrameScope&)=delete;
        FrameScope& operator=(const FrameScope&)=delete;
    };
    ImeIndicatorState imeState;
    std::unique_ptr<ImeStatusReader> imeReader;
    bool imeReaderFailed{};
    // What goes on now (bar/live_capsule.cpp).
    std::array<BarItem,livePills> liveButtons;
    ActivityPill activity;
    MicMonitor mic; // Open while the app runs, except in safe mode.
    std::shared_ptr<const MicSnapshot> micNow{std::make_shared<MicSnapshot>()};
    PrivacyShield privacy;
    // A look at every process can take long enough to be seen, so the regular ones happen on another thread.
    struct CaptureLook {
        std::mutex lock;
        HWND owner{}; // None once the app ends.
        bool busy{};
        unsigned number{}; // captureNumber when it began.
        std::optional<std::vector<std::wstring>> running;
    };
    std::shared_ptr<CaptureLook> captureLook{std::make_shared<CaptureLook>()};
    ULONGLONG captureLookAt{};
    unsigned captureNumber{}; // Of the looks made at once. What began before the last of them is out of date.
    std::vector<std::wstring> captureRunning; // What the last look found.
    bool captureUnknown{};                    // It found out nothing; logged once.
    void createLiveButtons();
    int measureLiveButtons(int room);
    int placeLiveButtons(int total);
    bool isLiveButton(HWND control) const;
    std::array<std::wstring,2> liveTip(int slot) const;
    void refreshLiveButton(int slot,bool measure);
    void setActivity(ActivityPill next);
    void micChanged();
    void updatePrivacyShield();
    void captureLooked();
    PrivacyShield lookForCapture();
    PrivacyShield withCapture(const std::optional<std::vector<std::wstring>>& running);
    void togglePrivacyShield();
    void showPrivacyShield(const PrivacyShield& next);
    std::wstring noticeBody(const Notice& notice,bool hide) const;
    void pressLive(int slot);
    std::array<BarItem,trayIconSlots+1> trayButtons;
    std::array<int,trayIconSlots> traySlots{-1,-1,-1};
    TrayApps trayApps;
    std::shared_ptr<const TraySnapshot> traySnapshot;
    HWND trayHoverTarget{};
    bool trayStarted{};
    int trayPage{},trayPageRows{};
    TaskbarPeek trayPeek; // The hidden taskbar shown for the notification area, hidden again afterwards.
    void updateTrayPeek();
    HWND moduleButton(int module) const;
    void syncTrayApps();
    void updateTrayApps();
    int measureTrayButtons(int total,int maximum);
    void createTrayButtons();
    void hoverTray(HWND control);
    void showTrayTip();
    const TrayItem* trayItem(int index) const;
    void trayBarCommand(int slot);
    void trayPanelCommand(int id,int event);
    void showSystemTray();
    void activateTrayItem(const TrayItem& item);
    void layoutTrayPanel(int w,int h);
    void drawTrayPanel(HDC dc,RECT area);
    bool drawTrayButton(const DRAWITEMSTRUCT& item,HWND parent,COLORREF background,bool focused,bool pressed,bool hover);
    bool trayContextMenu(HWND parent,HWND child,LPARAM position);
    std::vector<HWND> panelChildren,toolChildren,dockChildren;
    SettingsPane settingsBody, settingsNav;
    SettingsChoicePopup settingsChoicePopup;
    struct SettingsPageBuilder;
    std::vector<SettingsRow> settingsRows;
    std::vector<HWND> settingsLinks;
    SIZE settingsSize{};
    bool settingsResizing{};
    int settingsBuiltPage{-1};
    bool settingsLayout{}, settingsBuilding{}, systemLight{true};
    bool settingsHeaderRule{}; // The page is scrolled, so a line divides it from the header.
    // The plate behind the selected page of the sidebar, and its way there from the one before.
    struct SettingsPlate {int page{-1}; double from{}; int to{}; ULONGLONG start{}; bool waiting{};
        double drawn{};} settingsPlate; // drawn: where the last picture of the list has it.
    double settingsPlateTop() const;
    int settingsNavWidth() const;
    void moveSettingsPlate(int top);
    void redrawSettingsPlate(double from,double to); // The rows between two of its places.
    void startSettingsPlate(); // Once the new page can be seen.
    void animateSettingsPlate();
    void drawSettingsPlate(HDC dc,RECT row) const;
    void updateSettingsHeaderRule();
    void layoutSettings(bool resized=false);
    void paintSettings(HWND window,bool now=true);
    RECT settingsPageArea() const; // Header and page: all but the list of pages, in the window.
    // Places the rows of a page in its pane; left and content: its column there.
    void layoutPaneRows(SettingsPane& pane,std::vector<SettingsRow>& rows,int left,int content,const RECT& mainArea);
    void placeSettingsEdit(ControlMoves& moves,HWND control,const RECT& face,int leftPadding) const;
    const SettingsPane* pagePane(HWND window) const; // The page of the settings or of the store; null for another.
    void updateWeatherSettings();
    void themeSettingsList(HWND list) const;
    void openSettingChoices(int id,std::vector<SettingOption> options,int selected);
    void closeSettingChoices(bool restoreFocus=false);
    void layoutSettingChoices();
    void revealSettingChoices();
    void selectSettingChoice(int index);
    bool handleSettingsInput(const MSG& msg);
    static LRESULT CALLBACK settingsChoiceFrame(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK settingsChoiceList(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    void scrollSettings(SettingsPane& pane,int scroll);
    void ensureSettingVisible(HWND child);
    RECT settingsScrollTrack(const SettingsPane& pane) const;
    RECT settingsThumb(const SettingsPane& pane,RECT track) const;
    RECT settingsEditFrame(HWND edit) const;
    void drawSettingsEdit(HDC dc,HWND edit,const ui::Theme& theme) const;
    bool focusSettingsEditAt(HWND parent,POINT point) const;
    LRESULT settingsPaneMessage(SettingsPane& pane,UINT message,WPARAM w,LPARAM l);
    static LRESULT CALLBACK settingLabelSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK settingsCueSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    std::vector<DockItem> dockItems;
    std::vector<AppItem> results;
    // Candidates from plugins, at the end of results as AppKind::plugin items whose target is their key.
    struct PluginSearchRow {
        std::wstring key,plugin,id,title,secondary;
        uint64_t generation{};
        wchar_t glyph{};
        bool quickAction{}; // Matched by the app itself; choosing it runs the action id.
        bool operator==(const PluginSearchRow&) const=default;
    };
    std::vector<PluginSearchRow> searchRows;
    std::wstring searchAsked; // What files and plugins were last asked for; empty while nothing is.
    std::optional<AppItem> searchPress; // The row under the button of the mouse, which a release opens.
    void askSearchSources();
    void endSearchSources();
    bool searchWaiting() const;
    const wchar_t* searchStatus() const;
    std::wstring pluginQuery; // What plugins were last asked; empty while no search is shown.
    std::vector<std::wstring> pluginSearchTargets; // Explicit @provider routing target passed to PluginManager.
    uint64_t pluginQueryGeneration{};
    void askSearchPlugins(const std::wstring& query);
    void endPluginSearch();
    std::vector<PluginSearchRow> pluginSearchRows() const;
    const PluginSearchRow* searchRow(std::wstring_view key) const;
    void refreshPluginSearch();
    // A command after ">" and the one place a text after "@name " is for (app/tool/action_palette.h). The
    // providers are those that can be named now: the app's own searches and the running plugins that search.
    std::vector<PaletteProvider> searchProviders;
    void readSearchProviders(const std::wstring& typed);
    PaletteRoute searchRoute(const std::wstring& typed) const;
    bool runPaletteRow(const AppItem& item); // True for a row of a command or a provider, whatever came of it.
    static LRESULT CALLBACK searchInputSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    IconCache icons;
    DockPictures<DockImages::Image> dockImages;
    struct DockIconWatch {
        std::wstring exe;
        ULONGLONG writeTime{}, fileSize{};
        bool known{}, exists{};
        bool pendingReload{}, pendingFresh{};
        ULONGLONG retryAt{};
        int attempts{};
    };
    std::vector<DockIconWatch> dockIconWatches;
    RefreshDelay refreshDelay;
    ComPtr<IStream> artStream;
    std::unique_ptr<Gdiplus::Bitmap> art;
    AudioSpectrum spectrum;
    SpectrumLevels spectrumLevels{};
    bool spectrumActive{};
    long long mediaSecond{-1};
    int measuredMediaWidth{};
    std::wstring measuredMediaTitle;
    // The shell is asked once per app; the panel repaints far more often than the players change.
    std::unordered_map<std::wstring,std::wstring> mediaAppNames;
    const std::wstring& mediaAppName(const std::wstring& appId);
    void loadArtwork();
    void updateSpectrumActivity();
    void refreshSpectrum();
    void drawSpectrum(HDC dc,RECT bounds);
    long long mediaPosition() const;
    long long mediaSeekTarget(int sliderValue) const;
    void commitMediaSeek();
    void updateMediaControls();
    void updateMediaProgress(bool timelineChanged=false);
    void drawMediaDetails(HDC dc,RECT area,bool focused);
    std::vector<ui::Plate> mediaPlates() const;
    // The wave behind the media panel (app/panels/media_wave.cpp).
    ui::Wave wave;
    bool waveListening{},waveMoving{};
    unsigned waveFrames{};
    long long waveFrame{};
    bool waveShown() const { return panel==Panel::media&&!highContrast(); }
    void updateWaveActivity();
    void animateWave(long long now);
    void paintWave(const ui::OverlayPixels& target) const;
    ui::CapsuleMotion motion;
    std::unique_ptr<ui::CapsuleTrace> capsuleTrace,dropdownTrace;
    ULONGLONG motionTickStarted{};
    NoticeBanner banner;
    std::wstring status,video,clock;
    std::wstring firstVideo; // Of the start, until its device is ready or another wallpaper is chosen.
    ShellSnapshot explorer;
    // Hides that failed since the last success, and video restarts left after an Explorer restart.
    int hideFailures{},videoRetries{};
    VideoLosses videoLosses;
    void videoClosed();
    bool sessionEnding{};
    // The virtual screen. The desktop windows move with it even when the primary monitor does not change.
    RECT desktopArea{};
    bool desktopMoved{};
    HWND fullscreenWindow{}; // The full-screen window that suppressed the bar on the primary monitor.
    void settleDesktop();
    int page{},scenarioStep{},galleryPage{};
    struct GridFolder {
        AppItem item;
        int parentOffset{};
        std::wstring parentQuery;
    };
    HWND gridViewport{},gridScroll{},gridTooltip{};
    int gridThumbGrab{-1}; // Where the pointer holds the scroll thumb, while it is dragged.
    bool gridScrollHover{};
    static LRESULT CALLBACK gridScrollSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    std::vector<HWND> gridButtons;
    std::vector<AppItem> gridMatches; // The items of the list, without those of folded sections.
    // The sections of the list; empty without headings. kind is set where a heading of launcher::SectionKind
    // starts, letter where a group of the list of all apps does.
    struct GridSection {
        size_t first{},count{};
        int kind{-1};
        std::wstring letter;
    };
    std::vector<GridSection> gridSections;
    std::array<HWND,launcher::sectionKinds> gridHeadings{};
    int gridHeadingHeight(const GridSection& section) const;
    int gridGutter() const;
    int gridViewportWidth() const;
    int gridHeadingTop(size_t index) const;
    void placeGridHeadings();
    void drawGridHeading(const DRAWITEMSTRUCT& item);
    void buildGridSections(const std::vector<AppItem>& catalog);
    void revealGridHeading(int kind);
    void toggleGridSection(int kind);
    void drawGridLetters(HDC dc,const RECT& dirty);
    void focusGridItem(size_t at);
    // How often and when apps were opened from the launcher. Nothing is read or written in safe mode.
    std::vector<LauncherUse> launcherUses;
    bool launcherUsesRead{};
    void forgetLauncherUses();
    std::vector<std::wstring> recentTargets() const;
    std::vector<GridFolder> gridFolders;
    std::unordered_map<std::wstring,std::vector<std::wstring>> gridFolderIcons;
    launcher::Layout gridLayout;
    launcher::Filter gridFilter{};
    launcher::Order gridOrder{};
    size_t gridFirst{};
    int gridOffset{},gridScrollTarget{},gridWheelRemainder{};
    // Runs with the frame clock of App::animate().
    launcher::ScrollMotion gridScrollMotion;
    std::chrono::steady_clock::time_point gridScrollFrame;
    // Tiles cut off by the edge of the list show another strip in every frame. While it moves they are drawn
    // once and copied from there.
    struct GridPicture {
        HBITMAP bitmap{};
        UINT state{};
        double level{};
        GridPicture()=default;
        GridPicture(const GridPicture&)=delete;
        GridPicture& operator=(const GridPicture&)=delete;
        ~GridPicture(){if(bitmap)DeleteObject(bitmap);}
    };
    std::unordered_map<HWND,GridPicture> gridPictures;
    void stopGridScroll() { gridScrollMotion={};gridPictures.clear(); }
    void paintGridTile(const DRAWITEMSTRUCT& item);
    // Hover and press levels, and the focus of the search field, for the controls that are away from rest.
    struct ControlFade {
        double level{}, target{};
        std::chrono::steady_clock::time_point last;
    };
    std::unordered_map<HWND,ControlFade> launcherFades;
    double launcherLevel(HWND control,double target);
    void repaintLauncherControl(HWND control);
    // The old content of the list fades out over the new one, in a window that lets the mouse through.
    ui::Crossfade gridFade;
    std::optional<std::chrono::steady_clock::time_point> gridFadeStarted; // Empty until its first frame.
    int gridFadeOffset{};
    void beginGridFade();
    void endGridFade();
    // The scroll bar shows while it is used and then fades away.
    double gridBarLevel{},gridBarTarget{};
    std::chrono::steady_clock::time_point gridBarFrame;
    bool gridBarStays{}; // Windows or high contrast asks for scroll bars that do not hide.
    void showGridBar();
    void fadeGridBar(double target);
    bool launcherFading() const;
    void animateLauncherFades();
    void finishLauncherFades();
    void stopLauncherFades();
    bool gridBindingsDirty{}, gridMenuOpen{};
    // The launcher fades with the frame clock of App::animate(); nothing here means that it is at rest.
    std::optional<ui::motion::Clock> launcherStarted;
    double launcherAlpha{1.0},launcherAlphaFrom{1.0};
    BYTE launcherOpacity() const { return static_cast<BYTE>(std::lround(launcherAlpha*255)); }
    void startLauncherMotion();
    void animateLauncher();
    void finishLauncherMotion();
    void presentLauncher();
    std::wstring gridTooltipText;
    void buildLauncher();
    void filterGrid();
    void showGridOffset(int offset);
    void turnGridTiles(size_t from);
    void queueGridImages();
    void showGridImages(const std::vector<std::wstring>& arrived);
    void takeGridImages(const std::vector<std::wstring>& arrived);
    void scrollGrid(int offset,bool animate);
    void animateGridScroll();
    void showGridLocation(int offset,std::wstring query);
    void openGridItem(size_t at);
    void launchGridApp(AppItem item);
    void leaveGridFolder();
    void launcherCommand(int id);
    bool contextLauncher(HWND item,POINT position);
    bool contextFile(HWND item,POINT position,AppItem file);
    bool gridMotionEnabled() const;
    COLORREF launcherPictureTone() const;
    COLORREF launcherFolderFace() const;
    COLORREF launcherBackground() const;
    COLORREF launcherEdge() const;
    COLORREF launcherQuiet() const;
    COLORREF launcherFace(COLORREF under,double level) const;
    void drawLauncher(HDC dc,RECT area);
    void drawGridItem(const DRAWITEMSTRUCT& item,double level);
    launcher::Chrome launcherChrome() const;
    std::wstring launcherCaption() const; // What the list is narrowed or reordered by; empty for the plain list.
    void positionGrid();
    // The launcher that covers the screen (Config::launcherStyle 0): pages of tiles on a blurred picture of the
    // wallpaper. gridOffset is the number of the page there, and gridFirst the first item on it.
    bool launcherFull{}; // Decided when the launcher opens; a change of the setting applies from the next time.
    bool launcherScreen() const { return launcherFull&&toolType==Tool::apps; }
    launcher::Pages gridPages; // Of the root, or of the folder that is open.
    launcher::Folder screenFolder;
    launcher::Dots screenDots;
    RECT screenContent{};        // What the bar and the Dock left free when it was laid out, in the window.
    size_t screenKeep{SIZE_MAX}; // The item whose page is shown again after a new layout.
    std::vector<HWND> gridDots;
    launcher::WheelPager gridWheel;
    // A press that may become a drag of the pages. from is the tile under it, or nothing on empty ground.
    // inert: on a card, where letting go closes nothing.
    struct ScreenPress { bool held{},dragging{},inert{}; HWND from{}; POINT start{},last{}; DWORD lastTime{}; double speed{},origin{}; } screenPress;
    RECT launcherContent() const;
    std::wstring screenCaption() const;
    RECT screenResults(int statusHeight) const;
    void positionScreen();
    void placeScreenHeader();
    void showGridPage(int page);
    void turnGridPage(int page,bool animate);
    void paintGridPage();
    void updateGridDots();
    void orderScreenPages();
    void drawLauncherScreen(HDC dc,RECT area);
    void drawScreenItem(const DRAWITEMSTRUCT& item,double level);
    void drawScreenTile(HDC dc,const AppItem& entry,RECT bounds,COLORREF under,double level,bool focus);
    void drawGridDot(const DRAWITEMSTRUCT& item);
    bool onLauncherCard(HWND control) const;
    COLORREF launcherUnderColor(HWND control) const;
    COLORREF launcherFieldColor() const;
    void drawLauncherField(HDC dc,POINT origin);
    void paintLauncherUnder(HDC dc,HWND control,const RECT& area) const;
    bool handleScreenKey(const MSG& msg,size_t item);
    bool handleScreenMouse(const MSG& msg);
    bool handleScreenInput(const MSG& msg);
    bool turnScreenWheel(const MSG& msg);
    void pressGridDot(int at);
    void closeLauncherScreen();
    ScreenPress takeScreenPress();
    void endScreenPress(bool settle=false);
    // A press that met pictures on their way was dropped. The next press on a tile then comes as the second of
    // a double click, and the button going up after a dropped press of the right button opens no menu.
    bool screenPressDropped{},screenMenuDropped{};
    bool settleScreenForPress(const MSG& msg,bool onPages);
    // The picture behind it. The large one lives only while the launcher is open.
    launcher::Backdrop backdropLoader;
    launcher::Backdrop::Picture backdropPicture;
    HDC backdropDc{};
    HGDIOBJ backdropOld{};
    unsigned backdropAsked{};
    launcher::BackdropTone backdropTone{};
    bool backdropWanted() const;
    void requestBackdrop();
    void showBackdrop(unsigned number,launcher::BackdropTrouble trouble);
    void awaitBackdrop();
    std::chrono::steady_clock::time_point backdropAskedAt;
    launcher::BackdropPatience backdropPatience;
    void dropBackdropPicture();
    void releaseBackdrop();
    ui::Crossfade backdropFade; // A picture that comes after the launcher is shown lets the plain look through.
    std::optional<std::chrono::steady_clock::time_point> backdropFadeStarted;
    // Movement there: pictures on a stage above the window, which has its final look underneath and shows
    // nothing of what the pictures stand for until they are at rest.
    ui::MotionStage screenStage;
    struct ScreenPicture { RECT area{}; ui::MotionStage::Paint paint; };
    std::optional<ScreenPicture> screenPicture(int page);
    bool openScreenStage();
    struct PageSlide {
        launcher::PageStrip strip;
        std::vector<std::pair<int,int>> layers; // A page and the number of its picture.
        ui::motion::Clock clock;
        bool active{};
    } pageSlide;
    bool gridBlank{}; // The tiles show nothing: pictures of the pages move above them.
    bool syncPageSlide();
    bool placePageSlide();
    bool slideGridPages(int page);
    void endPageSlide();
    void holdGridPages();
    void dragGridPages(int moved);
    void releaseGridPages(int moved,double speed);
    struct ScreenSwap {
        // The launcher that opens has a picture for every row of its page, the one that closes a single one.
        // lift: how far below its place it is; shown: how much of it can be seen. from: where it turned round.
        struct Row { int layer; RECT area; double lift{},shown{},liftFrom{},shownFrom{}; };
        std::vector<Row> rows;
        int lift{}; // How far below its place the content starts, or ends when it leaves.
        bool leaving{},turned{},whole{}; // turned: it comes back from where it was. whole: one picture.
        bool prepared{},active{};
        int out{-1},in{-1};
        RECT outArea{},inArea{};
        double outScale{1},inScale{1};
        POINT focus{};
        int duration{1};
        ui::motion::Clock clock;
    } screenSwap;
    bool screenVeil{}; // Nothing between the field and the dots is shown: pictures of it change places.
    std::pair<size_t,size_t> screenRowItems(int row) const;
    int addScreenRow(int row,const RECT& area);
    bool addScreenRows();
    void recolorScreenRows();
    bool leaveScreenContent(bool picture=true);
    void enterScreenContent(double outScale,double inScale,std::optional<POINT> focus,int duration,bool arrive=true);
    bool placeScreenSwap(double progress);
    void endScreenSwap(bool repaint);
    bool screenMoving() const;
    void animateScreenMotion();
    void stopScreenMotion(bool repaint);
    void startScreenShow();
    // The icon and the name of a tile as a picture with transparency, by the target of its item. Kept only
    // while the launcher covers the screen, and for no more than the pages around the one on screen.
    // used: when it was last asked for, by screenTileUse.
    // face: what a folder was painted with, which follows the picture behind the launcher.
    struct ScreenTile { HBITMAP bitmap{}; DWORD* pixels{}; AppItem item; unsigned long long used{}; COLORREF face{CLR_INVALID}; };
    unsigned long long screenTileUse{};
    size_t screenTileReach{}; // The most tiles a page has had since the pictures were last thrown away.
    void trimScreenTiles(size_t keep);
    // What the pictures were painted for. They are all painted anew when any of it changes.
    struct ScreenTileStamp {
        int width{},height{},icon{};
        COLORREF text{},card{},accent{},quiet{};
        HFONT font{};
        bool operator==(const ScreenTileStamp&) const=default;
    } screenTileStamp;
    std::unordered_map<std::wstring,ScreenTile> screenTiles;
    const ScreenTile* screenTile(const AppItem& entry);
    void clearScreenTiles();
    void forgetScreenTiles(const std::vector<std::wstring>& targets);
    void drawScreenContent(HDC dc,const AppItem& entry,RECT bounds,int pressed);
    // ui::paintTransparent for whatever shows icons: both of its drawings get the same ones.
    bool paintScreenIcons(DWORD* pixels,int wide,int tall,const std::function<void(HDC,COLORREF)>& draw);
    launcher::HeldIcons heldIcons;
    bool paintScreenTiles(DWORD* pixels,int wide,int tall,int sheet,POINT origin,bool over);
    ui::MotionStage::Paint screenPagePaint(int sheet);
    // Icons above the size that is kept (DockImages::keptSide), loaded for the tiles that are drawn larger.
    launcher::SharpIcons sharpIcons;
    std::unordered_set<std::wstring> sharpAsked;
    void showSharpIcons();
    void warmScreenTiles();
    // The icons of the launcher that covers the screen, at the size of its tiles. When it has been closed for a
    // while, they are packed, and the icons that the app keeps at 128 pixels are let go.
    launcher::IconShelf launcherShelf;
    struct ShelfRest {
        std::vector<launcher::IconShelf::Want> first; // What the first page showed last.
        int side{};                                   // The size of its icons and the room for them.
        size_t budget{};
    } shelfRest;
    // Until the launcher has all that it shows first, also where it has not been opened yet.
    launcher::IconsAhead launcherAhead;
    bool launcherOpened{}; // It has covered the screen since the start.
    void loadLauncherAhead();
    std::vector<launcher::IconShelf::Want> firstScreenWants();
    launcher::Pages measureRootPages(const RECT& content) const;
    std::unordered_set<std::wstring> gridImagesAsked;     // Asked for since the page on screen was shown.
    int launcherRestTries{};                              // Since the launcher closed, with icons still on their way.
    int shelfTileSide() const;
    int shelfSmallSide() const;
    size_t shelfBudget() const;
    std::vector<launcher::IconShelf::Want> shelfWants(size_t first,size_t last) const;
    void shelveLauncherIcons(const std::vector<std::wstring>& targets);
    void askGridImagesLeft();
    void restLauncherIcons();
    // The names under the icons, 13 DIP: between the small and the normal text of the app.
    struct ScreenLabel { HFONT face{},from{}; int size{}; } screenLabel;
    HFONT screenLabelFont();
    unsigned displayHz{60};
    HANDLE frameClock{};
    long long motionStarted{},motionLast{},motionFrequency{},frameDue{};
    bool frameArmed{};
    int motionFrames{};
    double largestFrame{};
    std::vector<std::wstring> galleryDisplayed;
    ULONGLONG started{ticks()},dismissAfter{},noticeUntil{};
    bool registered{},shellHidden{},sessionRehide{},temporaryTray{},guard{},barGlass{},dropdownGlass{},dockGlass{},opaque{},contrast{},full{},locked{},screenOff{},sleeping{};
    PowerSaving powerSaving; // The battery saver or the energy saver of Windows.
    bool history{},exiting{},searchIndexStarted{};
    bool initialized{},closeRequested{},paintReady{};
    // Updates. The updater is a separate program that runs only while asked; nothing of it stays.
    HANDLE updater{};
    bool updateCheckQuiet{},updateNoticeShown{};
    update::Status updateStatus;
    update::State updatePageState{};
    bool updatePageRunning{};
    std::wstring updateProblem; // What the status file cannot say: the updater did not start or end.
    void reportHealth();
    bool updatesInstalled() const; // Whether this copy was installed and can update itself.
    std::wstring installedPreviousVersion() const; // The version a rollback would return to, if any.
    bool startUpdater(const wchar_t* command);
    void pollUpdater();
    update::Status currentUpdateStatus() const;
    std::wstring updateProgressText(const update::Status& status) const;
    void updateCommand(int id,int wasToggle);
    void selectUpdateChannel(int channel);
    void scheduleUpdateCheck();
    void checkForUpdatesQuietly();
    void showUpdateNotice();
    void updateNoticeEvent(UINT event);
    void removeUpdateNotice();
    int p(int amount) const { return dip(amount,scaledDpi(dpi,cfg.uiScale)); }
    bool lightTheme() const { return forcedLight?*forcedLight:cfg.systemTheme?systemLight:cfg.light; }
    Palette palette() const { return forcedPalette?*forcedPalette:paletteFor(lightTheme(),contrast); }
    // The colours of either theme, or of the high-contrast scheme, whichever is in use.
    Palette paletteFor(bool light,bool highContrast) const {
        // The appearance editor of the debug menu replaces a theme's colours as a whole.
        if(!highContrast&&appearanceEdit.palette[light?1:0])return *appearanceEdit.palette[light?1:0];
        return paletteBase(light,highContrast);
    }
    // The accent that the settings give: the chosen one, or that one tinted by the wallpaper.
    COLORREF restingAccent(bool light) const {
        const std::array<COLORREF,4> darkTints{ui::night.accent,RGB(164,214,235),RGB(236,202,151),RGB(212,200,246)};
        const std::array<COLORREF,4> lightTints{ui::day.accent,RGB(44,105,129),RGB(137,89,41),RGB(103,77,165)};
        const auto accent=(light?lightTints:darkTints)[static_cast<size_t>(cfg.tint)];
        if(!cfg.wallAccent||wallpaperTint==CLR_INVALID)return accent;
        return ui::mix(ui::mix(wallpaperTint,accent,.65),(light?ui::day:ui::night).text,.26);
    }
    // The colours that the settings give, before the appearance editor.
    Palette paletteBase(bool light,bool highContrast) const {
        Palette color=light?ui::day:ui::night;
        color.accent=restingAccent(light);
        // The colour of the album art, while something plays. A high-contrast scheme has its own accent below.
        if(!highContrast&&ambientAccent[light?1:0]!=CLR_INVALID)color.accent=ambientAccent[light?1:0];
        if(highContrast){
            color.base=GetSysColor(COLOR_WINDOW);color.card=GetSysColor(COLOR_BTNFACE);color.text=GetSysColor(COLOR_WINDOWTEXT);
            color.quiet=color.text;color.accent=GetSysColor(COLOR_HOTLIGHT);color.sidebar=color.card;color.raised=color.card;
            color.hover=GetSysColor(COLOR_3DFACE);color.line=GetSysColor(COLOR_WINDOWTEXT);color.track=GetSysColor(COLOR_3DSHADOW);
        }
        color.focus=ui::mix(color.accent,color.text,.1);
        return color;
    }
    // Values of the appearance editor of the debug menu. Each is used in place of its setting or constant
    // while it is set; none is saved, and closing the editor clears them.
    struct AppearanceEdit {
        std::array<std::optional<Palette>,2> palette; // Dark, light.
        std::optional<std::wstring> face;
        std::array<std::optional<ui::TypeStyle>,7> type; // caption, body, strong, title, hero, numeral, mono.
        std::optional<int> corner,cardCorner,spacing,opacity;
        bool empty() const {
            return !palette[0]&&!palette[1]&&!face&&std::none_of(type.begin(),type.end(),[](const auto& s){return s.has_value();})&&
                !corner&&!cardCorner&&!spacing&&!opacity;
        }
    } appearanceEdit;
    static constexpr std::array<ui::TypeStyle,7> typeRamp{ui::type::caption,ui::type::body,ui::type::strong,
        ui::type::title,ui::type::hero,ui::type::numeral,ui::type::mono};
    ui::TypeStyle typeStyle(size_t which) const { return appearanceEdit.type[which].value_or(typeRamp[which]); }
    std::wstring appearanceFace() const { return appearanceEdit.face?*appearanceEdit.face:cfg.face; }
    int panelCorner() const { return appearanceEdit.corner.value_or(cfg.corner); }
    int cardCorner() const { return appearanceEdit.cardCorner.value_or(ui::cardRadius); }
    int barSpacing() const { return appearanceEdit.spacing.value_or(cfg.spacing); }
    int surfaceOpacity() const { return appearanceEdit.opacity.value_or(cfg.surfaceOpacity); }
    // While a scope is open, palette(), lightTheme() and highContrast() give another theme: the component
    // window of the debug menu draws light and dark side by side with the shell's own drawing code.
    const Palette* forcedPalette{};
    std::optional<bool> forcedLight,forcedContrast;
    bool highContrast() const { return forcedContrast.value_or(contrast); }
    struct PaletteScope {
        App& app;
        const Palette* palette;
        std::optional<bool> light,contrast;
        PaletteScope(App& owner,const Palette& shown,bool isLight,bool isContrast):app(owner),
            palette(std::exchange(owner.forcedPalette,&shown)),light(std::exchange(owner.forcedLight,isLight)),
            contrast(std::exchange(owner.forcedContrast,isContrast)){}
        ~PaletteScope(){app.forcedPalette=palette;app.forcedLight=light;app.forcedContrast=contrast;}
        PaletteScope(const PaletteScope&)=delete;
        PaletteScope& operator=(const PaletteScope&)=delete;
    };
    HWND window(const wchar_t* cls,const wchar_t* title,DWORD style,DWORD ex,int w=0,int h=0);
    HWND child(HWND parent,const wchar_t* cls,const wchar_t* value,int id,int x,int y,int w,int h,DWORD style,bool visible=true);
    HWND button(HWND parent,const wchar_t* text,int id,int x,int y,int w,int h=33);
    bool handleInput(const MSG& msg);
    bool handleGridWheel(const MSG& msg);
    bool handleWeatherKey(const MSG& msg);
    bool handleGridKey(const MSG& msg);
    bool handleSearchKey(const MSG& msg);
    void init();
    void endStartPriority();
    void shutdown();
    void settingsChanged();
    void display();
    void material();
    void reserve();
    void unreserve();
    static void CALLBACK retryAppBar(HWND window,UINT msg,UINT_PTR id,DWORD time);
    void taskbar(bool hide,bool explicitlyRequested=false);
    void retryTaskbarRestore();
    bool recheckRestoredSpace(); // True when a restore has to follow.
    bool restoreTaskbarNow();
    void refreshRestoreNote();
    bool rebuildSettingsPage();
    void reconnect();
    void measureBar();
    // Moves the capsule towards a width; measureBar() calls it when the content changes.
    void startBarMotion(int total);
    void updateImeIndicator();
    void applyImeIndicator();
    void layoutBar(ui::CapsuleFrameSample* sample=nullptr);
    void animate();
    void scheduleFrame();
    void setPanel(Panel next,int module=0,ControlPage detailPage=ControlPage::overview);
    void changePanel(bool changingTab=false);
    void layoutDropdown();
    RECT placeDropdown(int w,int h) const;
    void alignDropdown();
    void presentDropdown(DropdownPose pose,ui::CapsuleFrameSample* sample=nullptr);
    void moveDropdownContent(int offset);
    void startDropdown(bool opening,bool changingTab=false);
    void animateDropdown(long long now);
    BYTE dropdownAlpha() const {return static_cast<BYTE>(std::lround(dropdownVisual.pose.opacity*255));}
    // The content window over the material fades on its own. Without the material it is the whole panel.
    BYTE contentAlpha(bool keyed) const {
        if(!keyed||!dropdownAlpha())return dropdownAlpha();
        return static_cast<BYTE>(std::max(1L,std::lround(dropdownVisual.pose.content*255)));
    }
    bool windowsMotion() const;
    bool remoteStill() const;
    bool animationsEnabled() const;
    bool overDropdown(POINT position) const;
    int dropdownInset() const {
        return panel==Panel::fresh||panel==Panel::calendar||panel==Panel::weather||panel==Panel::tray||panel==Panel::media||panel==Panel::plugin||controlOverview()?0:p(26);
    }
    int dropdownRoom() const; // Pixels below the bar that a panel may take.
    // The control centre overview (panels/control_center.cpp).
    bool controlOverview() const {return panel==Panel::control&&controlPage==ControlPage::overview;}
    // Panels that show hover as a plate in the material (updateControlHover).
    bool plateHover() const {return controlOverview()||panel==Panel::media;}
    ControlLayout controlRows; // As built: the plates, the text and the buttons all go by it.
    ControlLayout fittingControlRows() const;
    void fitControlCenter();
    void fitLauncher();
    SIZE controlCenterSize() const;
    void controlCenterWidgets();
    void nameControls();
    // What may change while the overview is open. Each touches only the controls that show it.
    void controlCardsChanged();
    void followVolume();
    void quickActionsChanged();
    void refreshOverview(); // Builds it anew when refreshRadioPanel asks for it and nothing is held.
    void turnControlPage(ControlPage next);
    std::array<ConnectionCard,2> controlCards;
    std::vector<PluginQuickAction> quickActionsSeen,shownQuickActions; // As last told by the plugins, and on the tiles.
    void pressPluginTile(int tile);
    // The page with all actions of the plugins.
    bool quickActionPage() const {return panel==Panel::control&&controlPage==ControlPage::plugins;}
    void quickActionPressed(const ListRow& pressed);
    void showControlTip();
    ui::Plate controlPlate(const ControlBox& box,int radius,ControlVeil veil) const;
    void addControlPlates(std::vector<ui::Plate>& plates,const ControlBox& box,ControlTile::Kind kind,bool hover) const;
    std::vector<ui::Plate> controlCenterPlates() const;
    void paintOnPlates(HDC target,const RECT& targetArea,const RECT& surfaceArea,std::span<const ui::Plate> plates,
        const std::function<void(HDC,RECT)>& paint) const;
    void paintOnDropdown(HDC target,const RECT& targetArea,const RECT& surfaceArea,const std::function<void(HDC,RECT)>& paint);
    ControlTile controlTile(int choice) const;
    int controlTileText(const ControlTile& tile,int wide) const;
    void drawControlTile(HDC dc,RECT r,const ControlTile& tile) const;
    static ControlLevel controlLevelOf(HWND control,bool volume,bool muted);
    void drawControlLevel(HDC dc,RECT r,const ControlLevel& level) const;
    void drawControlBattery(HDC dc,RECT r,const BatteryStatus& battery) const;
    void followBattery(); // While the overview is open.
    void drawControlCenter(HDC dc,RECT area);
    bool drawControlCenterButton(const DRAWITEMSTRUCT& item);
    void paintControlSlider(HWND control,HDC target);
    bool controlSliderInput(HWND control,UINT msg,WPARAM w,LPARAM l);
    void updateControlHover();
    bool volumeMuted{};
    std::array<int,2> controlWheelRemainder{};
    HWND brightnessDrag{};
    int brightnessDragStart{};
    RECT dropdownContent(RECT area) const {OffsetRect(&area,0,-dropdownInset());return area;}
    void drawPanelTitle(HDC dc,std::wstring_view title,int right,bool below=false) const; // below: after the way back.
    // The way from the bottom of a panel to the settings. Its text begins at the edge of the panel, its plate before it.
    void drawPanelLink(HDC dc,const RECT& box,std::wstring_view caption,bool hot,bool focused) const;
    int panelLinkWidth(std::wstring_view caption) const; // Pixels, with the 2 DIP around the plate.
    void panelWidgets(bool refresh=false);
    void mainCommand(int id);
    void panelCommand(int id,int event);
    void drawBar(HDC dc,RECT rect);
    void drawDropdown(HDC dc,RECT area,int contentOffset);
    void drawDropdownContent(HDC dc,RECT area);
    void drawCalendar(HDC dc,RECT area);
    void changeCalendarMonth(int direction);
    void drawDock(HDC dc,RECT rect);
    struct ButtonPaint {
        const Palette& colors;
        HDC dc;
        HWND window;
        RECT rect,cardBox;
        const std::wstring& caption;
        int id;
        COLORREF tint;
        bool hover,pressed,focused,disabled;
        void centered(Glyph glyph,int size,COLORREF color) const;
    };
    void drawButton(const DRAWITEMSTRUCT& item,HWND parent);
    void drawDockButton(const ButtonPaint& paint);
    void paintDockBeneath(const ButtonPaint& paint);
    void drawBarButton(const ButtonPaint& paint);
    void drawPluginButton(const ButtonPaint& paint);
    void drawLiveButton(const ButtonPaint& paint);
    void drawWeatherButton(const ButtonPaint& paint);
    bool drawPanelButton(const ButtonPaint& paint);
    void drawGalleryButton(const ButtonPaint& paint);
    void drawMaterialChoice(const ButtonPaint& paint);
    void drawSettingToggle(const ButtonPaint& paint);
    void drawSettingsNavButton(const ButtonPaint& paint,bool selected);
    void drawSettingsBodyButton(const ButtonPaint& paint);
    // The surfaces of the settings window: the ground under the page, the panel of the sidebar, and what is set
    // into a surface, as a field or a button.
    COLORREF settingsGround() const;
    COLORREF settingsPanel() const;
    COLORREF settingsInset(COLORREF under,double strength=1) const;
    void drawSettingsTile(HDC dc,RECT area,int page,int radius,int glyph,std::optional<Glyph> sign={}) const;
    void drawSettingsHeaderIcon(HDC dc,RECT area,Glyph glyph) const;
    bool settingsSearchBox(HWND edit) const; // Drawn as a search: the one of the settings and those for plugins.
    // What is under a control of the page: the card, the large card of the store, or the page itself.
    COLORREF settingsUnder(HWND control) const;
    void drawSettingsHero(HDC dc,RECT area,int tile) const;
    void paintSettingsUnder(HDC dc,HWND control,const RECT& client) const;
    void drawSettingsSlider(HDC dc,const RECT& area,RECT track,double share,bool enabled) const;
    bool drawToolChromeButton(const ButtonPaint& paint);
    void drawStoreChromeButton(const ButtonPaint& paint);
    // app_accessibility.cpp: what WM_GETOBJECT is answered with.
    std::optional<LRESULT> answerAutomation(HWND window,WPARAM w,LPARAM l);
    AccessibleTraits accessibleTraits(HWND control) const;
    std::vector<AccessibleText> paintedTexts(HWND window);
    static std::optional<bool> viewToggleState(HWND control);
    static LRESULT CALLBACK buttonSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK sliderSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    struct SettingsSliderSlide {HWND window{}; double from{}; int to{}; ULONGLONG start{};} settingsSliderSlide;
    void animateSettingsSlider();
    struct SliderDrag {HWND window{}; int offset{};} sliderDrag;
    bool sliderDragInput(HWND control,UINT msg,LPARAM l);
    static LRESULT CALLBACK scrollSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);

    void drawList(const DRAWITEMSTRUCT& item,HWND parent);
    void requestFiles(const std::wstring& input);
    // Shared by the search window and the launcher.
    static std::vector<AppItem> settingResults(const std::wstring& query);
    void appendFileResults(const std::wstring& query,std::vector<AppItem>& found,size_t most);
    void requestRadios();
    const wchar_t* networkSettingsLabel() const {
        return radio.usesEthernet()?L"Windows イーサネット設定を開く":L"Windows Wi-Fi 設定を開く";
    }
    void drawPanelContent(HDC dc,RECT area);
    void drawWeather(HDC dc,RECT area);
    int weatherY(int position,int panelHeight) const;
    RECT weatherHours(RECT area) const;
    int weatherHourCount(RECT area) const;
    void layoutWeatherHours(RECT area);
    void scrollWeatherHours(int step);
    void animateWeatherHours();
    bool weatherWheel(UINT message,WPARAM value,LPARAM position);
    void describeWeather();
    void animateTool();
    void closeTool();
    void animateDock();
    bool dockMotionEnabled() const;
    void updateDockHover();
    void hoverDock(int at);
    void reorderDock(int from,int to);
    void audioChanged(HWND control);
    // The pages of the control panel that are a list (panels/list_pane.cpp).
    ListPane listPane;
    bool listPage() const {return networkPage()||outputPage()||bluetoothPage()||quickActionPage();}
    int listPaneHeight() const;
    SIZE listPanelSize() const;
    void listWidgets(const wchar_t* title);
    void showList(std::vector<ListRow> rows,std::wstring empty);
    void layoutListPanel(int w,int h);
    void layoutList();
    void scrollList(int to);
    RECT listRowArea(size_t row) const;
    RECT listActionArea(size_t row) const;
    RECT listNameArea(size_t row) const;
    void pressList(HWND button);
    void listAction(const ListRow& pressed);
    bool listKey(const MSG& msg);
    void updateListHover();
    void showListName();
    std::vector<ui::Plate> listPlates() const;
    std::array<RECT,4> monitorCards(int width) const; // The three values and the graph.
    std::vector<ui::Plate> monitorPlates() const;
    // A button on the glass of a panel. The card colour is too close to the dark glass for something this small.
    COLORREF chipColor(bool hot=false) const {const auto& c=palette();return lightTheme()?hot?c.hover:c.card:hot?c.track:c.hover;}
    // The line around it. On glass the difference of the surfaces is enough.
    COLORREF chipEdge() const {return dropdownGlass&&!highContrast()?CLR_INVALID:palette().line;}
    void drawListRow(HDC dc,RECT r,size_t at) const;
    void paintList(HDC dc);
    static LRESULT CALLBACK listPaneProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    static LRESULT CALLBACK listPaneSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    // The list of the notification panel (panels/notice_pane.cpp).
    int noticePaneHeight() const;
    SIZE noticePanelSize() const;
    void animateNoticeStack();
    void finishNoticeStack();
    void noticeWidgets();
    void updateNoticePanel();
    void showNotices();
    int noticeLines(const Notice& notice);
    int noticeAt(const std::wstring& key) const;
    int noticeOf(HWND control,bool* close=nullptr) const;
    void layoutNoticePanel(int w,int h);
    void layoutNotices();
    void scrollNotices(int to);
    void focusNotice(int at,bool close=false);
    RECT noticeCellArea(const NoticeCell& cell) const;
    RECT noticeMainArea(const NoticeCell& cell) const;
    RECT noticeCloseArea(const NoticeCell& cell) const;
    std::wstring noticeCloseLabel(const NoticeCell& cell) const;
    std::wstring noticeName(const NoticeCell& cell) const;
    void dismissNotices(const std::vector<size_t>& rows);
    void openNotice(const std::wstring& source,int x,int y);
    void pressNotice(HWND control);
    bool noticeKey(const MSG& msg);
    bool noticeMenu(HWND control,LPARAM position);
    void updateNoticeHover();
    void requestNoticeIcons(const std::vector<Notice>& notices);
    bool toggleQuiet(const Notice& notice);
    void drawNoticeBanner(HDC dc);
    void releaseNoticeIcons();
    void drawNoticeIcon(HDC dc,RECT area,const std::wstring& source) const;
    void drawNoticeCell(HDC dc,RECT r,size_t at) const;
    void paintNotices(HDC dc);
    static LRESULT CALLBACK noticeProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    static LRESULT CALLBACK noticeSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    // The network page (panels/network_page.cpp).
    Wifi wifi; // Open only while its page is shown.
    bool networkPage() const {return panel==Panel::control&&controlPage==ControlPage::network;}
    void networkWidgets();
    void networkChanged();
    // The audio output page (panels/output_page.cpp).
    AudioMixer outputs; // As above. Reads no apps.
    bool outputPage() const {return panel==Panel::control&&controlPage==ControlPage::output;}
    void outputWidgets();
    void outputsChanged();
    void outputAction(const ListRow& pressed);
    // The Bluetooth page (panels/bluetooth_page.cpp).
    Bluetooth bluetooth; // As above.
    bool bluetoothPage() const {return panel==Panel::control&&controlPage==ControlPage::radio;}
    void bluetoothWidgets();
    void bluetoothChanged();
    void bluetoothAction(const ListRow& pressed);
    // The mixer of the control panel (panels/mixer_panel.cpp).
    AudioMixer mixer; // Open only while its page is shown.
    MixerPane mixerPane;
    bool mixerPage() const {return panel==Panel::control&&controlPage==ControlPage::mixer;}
    int mixerListHeight() const;
    SIZE mixerPanelSize() const;
    void mixerWidgets();
    void closeMixer();
    bool mixerHeld() const;
    void mixerChanged();
    void showMixer(std::shared_ptr<const AudioSnapshot> audio,bool rebuild);
    void arrangeMixer(std::vector<MixerRow> rows);
    void readMixerItem(MixerItem& item,const std::vector<std::wstring>& names);
    void layoutMixerPanel(int w,int h);
    void layoutMixer(bool all=true);
    void scrollMixer(int to);
    RECT mixerRowArea(const MixerItem& item) const;
    RECT mixerNameArea(const MixerItem& item) const;
    MixerItem* mixerItemOf(HWND control);
    void redrawMixerRow(HWND control);
    void moveMixerSlider(MixerItem& item,int value);
    void pressMixer(HWND control);
    void wheelMixer(int delta,POINT at);
    bool mixerKey(const MSG& msg);
    void updateMixerHover();
    void showMixerName();
    std::wstring mixerOutputNote(const MixerItem& item) const;
    std::vector<ui::Plate> mixerPlates() const;
    std::vector<ui::Plate> dropdownPlates() const {
        return controlOverview()?controlCenterPlates():panel==Panel::media?mediaPlates():mixerPage()?mixerPlates():
            listPage()?listPlates():panel==Panel::monitor?monitorPlates():std::vector<ui::Plate>{};
    }
    void drawMixerRow(HDC dc,RECT r,const MixerItem& item,bool hover) const;
    void paintMixer(HDC dc);
    static LRESULT CALLBACK mixerProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    static LRESULT CALLBACK mixerSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    void openRoute(unsigned route);
    // The debug menu exists in the development profile once the key sequence has unlocked it.
    bool debugMenuShown() const { return dataProfile()==DataProfile::development&&cfg.debugMenu; }
    int settingsPageCount() const { return static_cast<int>(pages.size())-(debugMenuShown()?0:1); }
    bool watchDebugSequence(const MSG& msg);
    void toggleDebugMenu();
    void openDebugPage();
    void drawDebugButton(const ButtonPaint& paint);
    // The animation window of the debug menu (app/debug/animation_window.cpp).
    HWND debugAnimation{};
    int debugReplayKind{-1},debugReplayStep{},debugLastReplay{-1};
    bool debugLoop{};
    std::wstring debugReplayNote;
    void showDebugAnimation();
    void closeDebugWindows();
    static LRESULT CALLBACK debugAnimationProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    LRESULT debugAnimationMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    void paintDebugAnimation(HWND hwnd);
    void drawDebugAnimationButton(const DRAWITEMSTRUCT& item);
    void layoutDebugAnimation();
    void startDebugReplay(int which);
    void stepDebugReplay();
    void stopDebugReplay();
    // The component window of the debug menu (app/debug/components_window.cpp).
    HWND debugComponents{};
    int debugCategory{},debugComponentsScroll{};
    bool debugContrast{};
    std::vector<DebugCell> debugCells;
    void showDebugComponents();
    void buildDebugComponents();
    void layoutDebugComponents();
    static LRESULT CALLBACK debugComponentsProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    static LRESULT CALLBACK debugThemeSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    LRESULT debugComponentsMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    bool debugLevelMessage(const DebugCell& cell,UINT msg,LPARAM l);
    void drawDebugCell(const DRAWITEMSTRUCT& item);
    void paintDebugComponents(HWND hwnd);
    int debugSectionHeight() const;
    Palette debugSectionPalette(int section) const;
    bool debugSectionLight(int section) const;
    // The panel a plugin button opens (app/panels/plugin_panel.cpp).
    struct PluginPanelUi {
        std::wstring plugin,panel,name;
        std::wstring error;                   // Why the plugin stopped; empty while it runs.
        std::shared_ptr<const ViewNode> view; // What it last drew; null while loading or stopped.
        RECT anchor{};                        // The button that opened it.
        uint64_t generation{};
        // A value the user set and the plugin has not drawn yet, with the number of that input.
        struct Held { uint64_t input; ViewType type; double number; bool on; std::wstring item,text; };
        std::map<std::wstring,Held> held;
        bool open{};                          // The manager has been told that it is open.
    } pluginPanel;
    PluginViewPane pluginPane;
    void openPluginPanel(int slot);
    void closePluginPanel();
    void tellPluginPanelTyping(); // The last of what was typed there, before the plugin hears that it is gone.
    void updatePluginPanel();
    void invalidatePluginButtons();
    RECT pluginPanelAnchor() const;
    SIZE pluginPanelSize() const;
    ViewNode pluginPanelRoot() const;
    void pluginPanelWidgets();
    void layoutPluginPanel(int w,int h);
    void pluginPanelInput(const ViewEvent& event);
    void pluginPanelCommand(int id,int event);
    void drawPluginPanel(HDC dc,RECT area);
    // Views plugins describe (app/panels/plugin_view_pane.cpp).
    COLORREF viewBackground(HWND pane) const;
    ViewMetrics viewMetrics() const;
    void drawViewPart(HDC dc,const ViewNode& node,RECT area,const ViewPartState& state);
    void drawViewGrid(HDC dc,const ViewNode& node,RECT area) const;
    void drawViewChart(HDC dc,const ViewNode& node,RECT area) const;
    void viewArtworkChanged(); // Draws the images on screen again; the plugins are not asked.
    // The art as large as the views on screen show it, the size used last at the end. Scaling a large picture down
    // takes too long to do for every drawing. Dropped with the art and when no view shows it.
    struct ViewArtwork { int side; std::unique_ptr<Gdiplus::Bitmap> image; };
    std::vector<ViewArtwork> viewArt;
    void drawViewArtwork(HDC dc,RECT r);
    void trimViewArtwork();
    // Hands what the user did in a pane to its owner, after the text of a live field that still waits. The owner may
    // show a new view, so this comes last.
    void sendViewEvent(PluginViewPane& pane,ViewEvent event);
    void beginFieldComposition(HWND edit); // An input method begins to write into a field of a plugin's view.
    // What a live field of the view still holds back, taken as the view goes away. Empty when nothing is to be told.
    std::optional<ViewEvent> leaveViewTyping(PluginViewPane& pane);
    static std::wstring typedField(const PluginViewPane& pane); // The field that has the keyboard, by its id.
    bool createViewPane(PluginViewPane& pane,HWND parent,const RECT& area);
    void showView(PluginViewPane& pane,ViewNode root);
    bool updateView(PluginViewPane& pane,ViewNode root); // The same, but false and nothing when both look alike.
    void fillView(PluginViewPane& pane,ViewNode root);   // Of these two: the root has the drafts already.
    void layoutViewPane(PluginViewPane& pane);
    void scrollViewPane(PluginViewPane& pane,int to);
    void revealViewControl(PluginViewPane& pane,HWND control);
    bool viewPaneKey(PluginViewPane& pane,const MSG& msg);
    static LRESULT CALLBACK viewPaneProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    static LRESULT CALLBACK viewSliderSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    LRESULT viewPaneMessage(PluginViewPane& pane,HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    // The plugin part window of the debug menu (app/debug/plugin_view_window.cpp).
    HWND debugViews{};
    PluginViewPane debugViewPane;
    bool debugViewContrast{};
    double debugViewLevel{40},debugViewSeconds{15};
    bool debugViewOn{true};
    std::wstring debugViewChosen{L"notes"},debugViewNote,debugViewTyped;
    void showDebugViews();
    void rebuildDebugViews();
    static LRESULT CALLBACK debugViewsProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    // The appearance editor of the debug menu (app/debug/appearance_window.cpp).
    HWND debugAppearance{};
    bool debugEditLight{};
    bool debugFontsPending{};
    void showDebugAppearance();
    void layoutDebugAppearance();
    void syncDebugAppearance();
    static LRESULT CALLBACK debugAppearanceProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    LRESULT debugAppearanceMessage(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    void paintDebugAppearance(HWND hwnd);
    void drawDebugAppearanceButton(const DRAWITEMSTRUCT& item);
    // Shows the edited values everywhere; fonts are made again only when they changed.
    void applyAppearanceEdit(bool fonts);
    void copyAppearanceEdit();
    // display() makes the fonts again; the debug windows' own controls are given the new ones.
    void refreshDebugFonts();
    int listItemHeight(int id) const;
    void drawArtwork(HDC dc,RECT r);
    static void drawArtwork(HDC dc,RECT r,Gdiplus::Bitmap& image);
    void showTool(Tool type);
    void openSettingsPage(int target); // An open window stays where it is.
    void dropTool();
    // Where a window of this kind opens, for the present scale and work area.
    RECT toolPlacement(Tool type,const RECT& work) const;
    RECT settingsRoom(HWND window) const;
    void fitSettings();
    std::optional<RECT> launcherRoom() const;
    bool launcherMoved{}; // The display changed under an open launcher: the next tick places it once more.
    // The settings keep their search box and list of pages, unless fullRebuild says that those are new as well.
    void buildTool(bool fullRebuild=false);
    void buildSettings();
    void fillSettingsPage(HWND kept=nullptr);
    void replaceSettingsPage(HWND kept=nullptr);
    bool settingsMotion() const;
    void settingsCommand(int id,int event);
    struct SettingsChange {
        bool changed{},rebuild{true};
        ConfigEffects effects;
    };
    // A look from a file. themeUndo: what the last pack that was applied changed, until it is taken back, another
    // file replaces the settings or Luardex ends.
    std::optional<ThemePackUndo> themeUndo;
    void exportTheme();
    void importTheme(SettingsChange& change);
    void undoTheme(SettingsChange& change);
    void themeChanged(const Config& before,SettingsChange& change);
    bool handleGeneralSettings(int id,SettingsChange& change);
    bool handleAppearanceSettings(int id,SettingsChange& change);
    bool handleBarSettings(int id,SettingsChange& change);
    bool handleDockSettings(int id,SettingsChange& change);
    bool handleWallpaperSettings(int id,SettingsChange& change);
    bool handleWidgetsSettings(int id,SettingsChange& change);
    bool handleNotificationsSettings(int id,SettingsChange& change);
    bool handleWeatherSettings(int id,SettingsChange& change);
    bool handleRecoverySettings(int id,SettingsChange& change);
    bool handlePluginSettings(int id,SettingsChange& change);
    void updatePluginUsage(); // Refreshes the plugin page's figures, and ends the measuring once it is gone.
    bool handlePluginWidgetSettings(int id,SettingsChange& change);
    void addDeskWidget(const std::wstring& plugin,const PluginWidget& widget);
    bool updateSettingsSelection(std::initializer_list<std::pair<int,bool>> choices);
    void selectSegment(HWND control);
    void animateSegments();
    void invalidateSegments(HWND row);
    void drawSettingSegment(const ButtonPaint& paint,HWND row);
    // The one selection that is sliding between segments, if any.
    struct SegmentSlide {HWND row{}; double from{}; int to{}; ULONGLONG start{};} segmentSlide;
    // The one toggle whose knob is sliding, if any. `id` is the setting id; the page is rebuilt under it.
    struct ToggleSlide {int id{}; double from{}; int to{}; ULONGLONG start{};} toggleSlide;
    int settingToggleState(int id) const; // -1: not a toggle on this page, else 0 or 1
    bool updateSettingToggle(int id,int was);
    void slideSettingToggle(int id,int was,bool immediate=false);
    void animateToggle();
    void finishSettingsChange(int id,const SettingsChange& change);
    void drawTool(HDC dc,RECT rect);
    void fillResults();
    void flushSearch();
    void openResult();
    void indexApps();
    void refreshWindows();
    void layoutDock();
    void placeDockButtons();
    void placeDockButton(size_t button);
    double dockSlideOffset(size_t button) const;
    double dockButtonSlot(size_t button) const;
    void beginDockDrag(HWND grabbed);
    void moveDockDrag();
    int endDockDrag();
    int dockDragInsertion() const;
    int dockDragLimit() const;
    bool dockPinned(const std::wstring& exe) const;
    int dockPinnedCount() const;
    void syncDockWatches();
    void requestDockIconReload(const std::wstring& exe,bool fresh);
    void noteDockIconArrivals(const std::vector<std::wstring>& arrived,const std::vector<std::wstring>& fallbacks);
    void retryDockIcons();
    void checkDockIconFiles();
    void refreshDockVisibility();
    int dockHiddenOffset() const;
    void startDockMove(double to);
    void animateDockMove();
    void finishDockMove();
    void placeDock();
    void selectDock(int at);
    void contextDock(int at);
    std::vector<HWND> dockPreviewWindows() const;
    bool overDockPreview(POINT point) const;
    bool pressingDockPreview() const;
    bool reachingDockPreview(int at,POINT point);
    bool showPreviewTiles(int centerX,LONG anchorTop);
    void dockPreviewCommand(HWND control);
    void drawPreviewButton(const DRAWITEMSTRUCT& item);
    void showDockPreview();
    void closePreview();
    HICON icon(const std::wstring& path);
    void startVideo(const std::wstring& path);
    void openFirstVideo();
    void addWallpaper(HWND owner);
    void applyWallpaper(const std::wstring& path,HWND owner,bool adding=false);
    void stopVideo();
    // The wallpaper page (panels/wallpaper_panel.cpp).
    WallpaperPane wallPane;
    WallpaperTab wallTab{};
    std::wstring wallpaperNow;  // The still picture Windows shows, as it told last.
    std::wstring stoppedVideo;  // Can be started again until another wallpaper is chosen.
    std::wstring wallpaperNote; // Why the last command came to nothing.
    const std::wstring& wallpaperShown() const;
    const std::vector<std::wstring>& wallpaperList() const;
    void watchWallpaper();
    void wallpaperChanged(std::wstring path);
    int wallpaperPaneHeight() const;
    SIZE wallpaperPanelSize() const;
    void wallpaperWidgets();
    void closeWallpapers(const WallpaperPane& pane);
    void refreshWallpapers(bool settled);
    void nameWallpapers();
    void showWallpaper();
    void layoutWallpaperPanel(int w,int h);
    TileGrid wallpaperGrid() const;
    RECT wallpaperTile(size_t at) const;
    RECT wallpaperCommandArea(size_t at,bool star) const;
    int activeWallpaper() const;
    void layoutWallpapers();
    void placeWallpaperCommands();
    void scrollWallpapers(int to);
    void updateWallpaperHover();
    void hoverWallpaper(int next);
    void saveWallpapers();
    void useWallpaper(size_t at);
    void toggleFavorite(size_t at);
    void forgetWallpaper(size_t at);
    bool wallpaperCommand(int id);
    void wallpaperMenu(size_t at,POINT where);
    bool wallpaperKey(const MSG& msg);
    void drawWallpaperPanel(HDC dc,RECT area);
    bool drawWallpaperButton(const ButtonPaint& paint);
    void drawWallpaperTile(HDC dc,RECT r,size_t at);
    void paintWallpapers(HDC dc);
    static LRESULT CALLBACK wallpaperPaneProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l);
    static LRESULT CALLBACK wallpaperPaneSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    void policy();
    void serviceChanged(WPARAM value);
    void updateWidgets();
    WidgetContent builtInContent(BuiltInWidget kind,WidgetSize size) const;
    COLORREF widgetAccent() const;
    WidgetStyle builtInStyle(BuiltInWidget kind,WidgetSize size,WidgetLook look,UINT pixels) const;
    std::optional<WidgetContrast> widgetContrast() const; // While such a scheme of Windows is on.
    std::wstring shellFace() const; // That display() has chosen.
    // On screen, for a built-in widget at a place of its own.
    WidgetItem::Spot builtInSpot(BuiltInWidget kind,WidgetSize sized,const std::wstring& monitor,int x,int y) const;
    void timer(UINT_PTR id);
    LRESULT handle(HWND window,UINT msg,WPARAM w,LPARAM l);
    LRESULT handlePaint(HWND hwnd);
    void measureMenuItem(MEASUREITEMSTRUCT& item,bool launcher) const;
    void drawMenuItem(const DRAWITEMSTRUCT& item,bool launcher) const;
    std::optional<LRESULT> handleDrawItem(HWND hwnd, LPARAM l);
    std::optional<LRESULT> handleCommand(HWND hwnd, WPARAM w, LPARAM l);
    std::optional<LRESULT> handleHorizontalScroll(HWND hwnd, WPARAM w, LPARAM l);
    std::optional<LRESULT> handleContextMenu(HWND hwnd, WPARAM w, LPARAM l);
};
}
