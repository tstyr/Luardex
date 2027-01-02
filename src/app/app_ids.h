#pragma once
#include "core/common.h"

namespace dx {
inline constexpr wchar_t dockClass[] = L"DesktopExtension.Dock";
inline constexpr wchar_t dockIndicatorClass[] = L"DesktopExtension.DockIndicator";
inline constexpr wchar_t dropdownClass[] = L"DesktopExtension.Dropdown";
inline constexpr wchar_t reserveClass[] = L"DesktopExtension.Reserve";
inline constexpr wchar_t tipClass[]=L"DesktopExtension.Tooltip";
inline constexpr wchar_t launcherImeActive[]=L"DesktopExtension.LauncherImeActive";
inline constexpr wchar_t launcherViewportClass[]=L"DesktopExtension.LauncherViewport";
inline constexpr wchar_t previewClass[] = L"DesktopExtension.Preview";
inline constexpr int previewCloseId = 1, previewOpenId = 2;
// The window of the plugin store (app/tool/store_window.cpp).
inline constexpr wchar_t storeClass[] = L"DesktopExtension.PluginStore";
inline constexpr wchar_t settingsPaneClass[] = L"DesktopExtension.SettingsViewport";
inline constexpr wchar_t developmentBarProperty[] = L"DesktopExtension.DevelopmentProfile";
inline constexpr wchar_t instanceMutex[] = L"Local\\DesktopExtension.ShellHost";
// A running instance receives routes by number, so new names go at the end.
inline constexpr std::array<std::wstring_view,33> routes{L"settings",L"search",L"apps",L"control",L"media",
    L"notifications",L"wallpaper",L"weather",L"monitor",L"mixer",L"gallery",L"dock",
    L"settings-general",L"settings-appearance",L"settings-bar",L"settings-dock",L"settings-wallpaper",
    L"settings-widgets",L"settings-media",L"settings-notifications",L"settings-weather",L"settings-monitor",
    L"settings-shortcuts",L"settings-performance",L"settings-recovery",L"settings-about",L"calendar",
    L"settings-plugins",L"settings-launcher",L"plugin-store",L"activity",L"widgets",L"setup"};
inline unsigned routeNumber(const std::wstring& name) {
    auto found=std::find(routes.begin(),routes.end(),name);
    return found==routes.end()?0u:static_cast<unsigned>(found-routes.begin())+1;
}

inline constexpr UINT slideFinished=WM_APP+23, radiosReady=WM_APP+24, filesReady=WM_APP+25, openSurface=WM_APP+27;
inline constexpr UINT appbarMessage = WM_APP + 20, appsReady = WM_APP + 21, restoreMessage = WM_APP + 22;
inline constexpr UINT gridImagesReady=WM_APP+28, dismissApps=WM_APP+29, trayAppsReady=WM_APP+30, toolFadeReady=WM_APP+32;
inline constexpr UINT pluginsReady=WM_APP+33;
inline constexpr UINT backdropReady=WM_APP+49; // The picture behind the launcher; wParam is the number of the request.
inline constexpr UINT sharpIconsReady=WM_APP+50; // Icons at the size of the launcher that covers the screen.
inline constexpr UINT pluginNetworkReady=WM_APP+47; // Windows reported a change, for events:network.
inline constexpr UINT imeStatusReady=WM_APP+34;
inline constexpr UINT noticeIconsReady=WM_APP+54; // Icons for the cards of the notification panel.
inline constexpr UINT micReady=WM_APP+58; // Another app uses the microphone, or no longer does.
inline constexpr UINT captureReady=WM_APP+59; // The programs that run have been looked through for the privacy shield.
inline constexpr UINT activityArrived=WM_APP+61; // --activity of another process has told of a task.
inline constexpr UINT mixerReady=WM_APP+35,wifiReady=WM_APP+36,bluetoothReady=WM_APP+38,outputsReady=WM_APP+39;
// videoDeviceReady: the video wallpaper of the start can open now.
inline constexpr UINT videoDeviceReady=WM_APP+52;
inline constexpr UINT pluginPackageReady=WM_APP+53; // The files of a plugin have been read, put in place or removed.
inline constexpr UINT pluginGalleryReady=WM_APP+57; // The list of published plugins, or its kept copy, has been read.
// startedDue: posted at the end of start-up, for the log.
inline constexpr UINT startedDue=WM_APP+51;
// healthDue: posted at the end of start-up. updateNoticeMessage: the update notification was used.
inline constexpr UINT healthDue=WM_APP+45, updateNoticeMessage=WM_APP+46;
inline constexpr UINT wallpaperFound=WM_APP+37;
inline constexpr UINT_PTR animationTimer=1, tickTimer=2, refreshTimer=3, edgeTimer=4, saveTimer=5, frameTimer=6, searchTimer=7, exerciseTimer=8, toolTimer=9, dockTimer=10, mediaTimer=11;
inline constexpr UINT_PTR toolFadeTimer=12,dockPreviewTimer=14,spectrumTimer=15,trayHoverTimer=16,dockSpaceTimer=17;

inline constexpr int detail=100, nav=200, setting=300, gridItemId=500, dockId=1000;
inline constexpr int gridBackId=setting+95, gridClearId=680, gridOptionsId=681,
    gridModeId=683, gridScrollId=684;
// The dots that stand for the pages of the launcher on the whole screen; at most launcher::dotLimit of them.
inline constexpr int gridDotId=560;
// Explorer takes a window as large as the screen for a game and hides its taskbar, unless the window says so.
inline constexpr wchar_t launcherNonRude[]=L"NonRudeHWND";
// The headings of the launcher's sections, in its viewport below the ids of the tiles.
inline constexpr int gridSectionId=400;
inline constexpr UINT_PTR noticeTimer=20, segmentTimer=21;
inline constexpr UINT_PTR toggleTimer=22, settingsSliderTimer=24;
inline constexpr UINT_PTR settingsPlateTimer=26; // While the selection of the sidebar is on its way.
inline constexpr UINT_PTR gridBarTimer=25; // The launcher scroll bar fades some time after its last use.
inline constexpr UINT_PTR screenWarmTimer=27; // Paints the tiles of the pages beside the one on screen, a few at a time.
inline constexpr UINT_PTR launcherRestTimer=28; // Once, some time after the launcher that covers the screen has closed.
inline constexpr UINT_PTR launcherAheadTimer=29; // While the icons that the launcher shows first are loaded ahead.
inline constexpr UINT launcherAheadPause=7000; // Milliseconds after a window has closed until that goes on.
inline constexpr UINT_PTR searchAskTimer=44; // Files and plugins are asked for the typed text once typing rests.
inline constexpr UINT_PTR controlTipTimer=43; // Once, for the tile under the pointer.
inline constexpr UINT_PTR captureTimer=45; // Once, for a change of the windows soon after the last look for recordings.
inline constexpr UINT_PTR storeTimer=46; // While the window of the plugin store arrives or leaves.
inline constexpr UINT_PTR activityTimer=47; // Once, when the pill of a task that is over goes or one is forgotten.
inline constexpr UINT_PTR welcomeTimer=48; // Once, shortly after Windows was unlocked.
inline constexpr UINT_PTR pluginUsageTimer=30; // Runs only while the plugin page is on screen.
inline constexpr UINT openWidgetFieldLater=WM_APP+55; // To a widget: the field that was pressed is to be typed in.
inline constexpr UINT stackStepLater=WM_APP+60; // To a widget in a stack: the one lParam places further on comes to the front.
inline constexpr UINT fieldComposed=WM_APP+56; // To a field: the input method has ended its composition.
inline constexpr UINT fieldPause=250; // Milliseconds without typing after which a plugin is given the text of a live field.
// updateTimer: while the updater runs. updateStartTimer and updateNoticeTimer: once each.
inline constexpr UINT_PTR updateTimer=40, updateStartTimer=41, updateNoticeTimer=42;
// On a segment: the first segment of its row, its place and the row's size. On the first: the choice.
inline constexpr wchar_t segmentRow[]=L"DesktopExtension.SegmentRow", segmentPlace[]=L"DesktopExtension.Segment",
    segmentChosen[]=L"DesktopExtension.SegmentChosen";
inline constexpr int launcherListSetting=220, launcherRecentSetting=221, launcherMotionSetting=222,
    launcherSmoothSetting=223, launcherFavoritesSetting=224, launcherIconSetting=240,
    launcherWidthSetting=241, launcherHeightSetting=242, launcherSpeedSetting=243;
inline constexpr int launcherPinnedSetting=225, launcherFrequentSetting=226, launcherAllSetting=227,
    launcherForgetSetting=228;
inline constexpr int launcherDensitySetting=229, launcherOrderSetting=230, launcherPositionSetting=231,
    launcherStyleSetting=232;
// Settings commands of the plugin page. The toggles take pluginToggle..pluginToggle+pluginListLimit-1.
inline constexpr int pluginOpenFolder=70, pluginReload=71, pluginRetry=72, pluginToggle=120, pluginRestart=160, pluginListLimit=32;
// Adding from a package file, the field that narrows the list, and removing one of the listed.
inline constexpr int pluginAdd=73, pluginFilterField=74, pluginFilterApply=75, pluginAddNote=76, pluginRemove=1024;
// Top bar buttons for plugin items. The bar's ids 1..9 are the built-in modules.
inline constexpr int pluginEdit=760,pluginSave=792,pluginCloseEditor=793,pluginValue=800;
// One per widget listed on the plugin page: put it on the desktop, show it there, edit its own settings.
inline constexpr int pluginWidgetPlace=860, pluginWidgetShow=892, pluginWidgetEdit=924, pluginWidgetRowLimit=32;
inline constexpr int pluginWidgetArrange=956;
// Stopping one plugin, and the text of what each uses; pluginListLimit rows each.
inline constexpr int pluginStop=960, pluginUsageText=992;
// What a listed plugin is given: opening that (pluginListLimit rows), one toggle for each permission of the open one,
// and the picture it brings of itself.
inline constexpr int pluginDetailOpen=1180, pluginPermission=1220, pluginSampleView=1240;
// The plugin store: the view of its list, what searches and narrows it, and its buttons; galleryOpen
// and galleryGet take pluginGalleryPageSize rows each, pluginUpdate and pluginSizeText pluginListLimit rows.
inline constexpr int pluginViewGallery=1261, galleryReload=1262, galleryQueryField=1263,
    galleryQueryApply=1264, galleryPrevious=1266, galleryNext=1267, galleryClear=1268,
    galleryUpdates=1269, galleryStatus=1270, galleryToInstalled=1271, galleryProgress=1272, galleryProgressHint=1273, galleryStatusHint=1274, pluginChangingNote=1275, galleryOpen=1280,
    galleryGet=1300,
    pluginUpdate=1320, pluginSizeText=1360;
static_assert(pluginSampleView<pluginViewGallery&&pluginChangingNote<galleryOpen&&galleryOpen+20<=galleryGet&&
    galleryGet+20<=pluginUpdate&&pluginUpdate+pluginListLimit<=pluginSizeText);
// How often each failed, under what it uses; pluginListLimit rows.
inline constexpr int pluginFailureText=1140;
// The line under each switch, which follows the plugin while the page waits to be made again; pluginListLimit rows.
inline constexpr int pluginStateText=1400;
static_assert(pluginSizeText+pluginListLimit<=pluginStateText);
// The other view of the store, for a repository that the user names, its box and its button; what
// is opened in the browser; the categories; and one button for each package of the release (storeAssetLimit).
inline constexpr int pluginViewDirect=1440, githubField=1441, githubCheck=1442, galleryHomepage=1443, gallerySource=1444,
    githubReleasePage=1445, galleryPill=1450, githubGet=1460;
static_assert(pluginStateText+pluginListLimit<=pluginViewDirect&&githubReleasePage<galleryPill&&galleryPill+9<=githubGet&&
    githubGet+20<=1480);
// On the plugin page: opens the store. In the header of its window: closing it, and the way back to the page.
inline constexpr int openPluginStoreSetting=1480, storeCloseId=1481, storeManageId=1482;
static_assert(storeManageId<1500);
inline constexpr int pluginButtonBase=1500, pluginBarSlots=8;
inline constexpr int dockIndicatorSetting=66, remoteMotionSetting=67;
inline constexpr int layoutFirstSetting=280, layoutExportSetting=284, layoutImportSetting=285,
    layoutRuleFirst=286, layoutRuleApply=289;
// The scenes that the user saves: for each of them a stride, with these parts.
inline constexpr int ownSceneSetting=1600, ownSceneStride=8, ownSceneNameField=1660, ownSceneSave=1661, ownSceneBack=1662;
// The setup of the first start, and the start after the sign-in.
inline constexpr int setupOpenSetting=1680, setupBackSetting=1681, setupNextSetting=1682, setupKeepSetting=1683,
    setupHideSetting=1684, startupSetting=1685;
inline constexpr int setupSteps=4;
// A whole desk as a file, below the theme packs.
inline constexpr int deskExportSetting=1670, deskImportSetting=1671, deskUndoSetting=1672;
inline constexpr int ownSceneUse=0, ownSceneWrite=1, ownSceneDelete=2, ownSceneWhen=3;
inline constexpr int autoSceneSetting=281, autoTopologySetting=282;
inline constexpr int shellDisplaySetting=292;
inline constexpr int languageChoiceSetting=293;
// On the appearance page: the accent follows the album art, and a look as a file to hand on, to take in, and to
// take back.
inline constexpr int ambientMediaSetting=294, themeExportSetting=295, themeImportSetting=296, themeUndoSetting=297;
// On the widgets page, for each built-in widget in the order of BuiltInWidget: its corner (four), its opacity, its
// size (four) and its look (three shown: dark, light, accent; up to four reserved in WidgetLook).
inline constexpr int widgetLookFirst=300, widgetLookStride=16, widgetLookCount=4;
inline constexpr int widgetLookCorner=1, widgetLookFainter=5, widgetLookStronger=6,
    widgetLookSize=7, widgetLookStyle=11;
static_assert(widgetLookStyle+4<=widgetLookStride);
// On the performance page: fewer drawings of the widgets of plugins while Windows saves battery, and none while a
// window hides them.
inline constexpr int widgetSaverSetting=275, widgetPauseSetting=276;
inline constexpr int widgetKeySetting=298; // On the widgets page: the key that brings them to the front.
inline constexpr int widgetHotKey=5; // For RegisterHotKey, beside 1 to 4 of App::init().
// The Dock's height, its distance from the edge it stands on, and how far its shadow reaches, in DIP.
inline constexpr int dockHeight=67, dockMargin=8, dockFringe=11;
// Settings commands of the debug page.
inline constexpr int debugHideSetting=250, debugAnimationSetting=251, debugComponentsSetting=252, debugAppearanceSetting=253;
inline constexpr int debugViewsSetting=254;
// Settings commands of the notifications page; quietNoticeFirst: one for each app of Config::quietNotices.
inline constexpr int noticeTextSetting=272, welcomeSetting=299, quietNoticeFirst=1060;
// Settings commands of the updates part of the about page, updateFirstSetting..updateLastSetting.
inline constexpr int updateCheckSetting=260, updateDownloadSetting=261, updateApplySetting=262,
    updateCancelSetting=263, updateRollbackSetting=264, updatePageSetting=265, updateChannelChoice=266,
    updateStartupSetting=267, updateAutoSetting=268, updateNotifySetting=269, updateProgressLabel=270;
inline constexpr int updateFirstSetting=updateCheckSetting, updateLastSetting=updateNotifySetting;

inline constexpr int trayModule=10, trayButtonBase=1400, trayIconSlots=3;
inline constexpr int imeIndicatorId=1399;
inline constexpr int debugButtonId=1398;
// The pills for what goes on now, from left to right.
inline constexpr int liveButtonBase=1390, activityPill=0, micPill=1, shieldPill=2, livePills=3;
inline constexpr int trayRowFirst=60, trayRows=6, trayNative=66, trayPrev=67, trayNext=68;
inline constexpr UINT_PTR trayPeekTimer=18;
inline constexpr UINT_PTR trayRestoreTimer=19; // Once, shortly after a taskbar show was requested.
inline constexpr UINT_PTR trayHideCheckTimer=31; // While Explorer answers a hide of the taskbar.
// Explorer shows the secondary taskbar again 50 to 120 ms after the primary one is gone, now and then later. Seen whole,
// it looks like one in use, which the check of every second leaves alone.
inline constexpr UINT trayHideCheckMs=160;
inline constexpr int trayHideCheckMost=10;
inline constexpr int calendarPrevious=34,calendarNext=35,calendarToday=36;
inline constexpr int controlStore=12; // The plugin store button of the overview, left of the settings button.
inline constexpr int controlWallpaper=23;
inline constexpr int wallpaperTabFirst=47; // Three of them.
inline constexpr int controlFocus=44,controlDisplay=45; // Quick actions that open a Windows settings page.
inline constexpr int mixerLink=27; // Opens the volume mixer of Windows.
// The first tiles of the plugins' quick actions on the overview, and the way to all of them.
inline constexpr int pluginTileFirst=50,pluginTilesAll=58;
inline constexpr int sceneFirst=70; // The scene switcher of the overview, in the order of sceneOrder.
inline constexpr int listRefresh=46; // Looks for the things of a list page again.
inline constexpr int ownSceneFirst=82; // The row of the scenes that the user saved, at most ownSceneMost.
inline constexpr int welcomeNotices=80,welcomeTasks=81; // On the card after an absence.
inline constexpr int noticeNow=6,noticePast=7,noticeCloseAll=24; // The two lists of the notification panel, and closing all of one.
inline constexpr int weatherEarlier=28,weatherLater=29;
inline constexpr int mediaSourceButton=22,mediaOpenSource=37; // Choose the app to follow; bring that app forward.
inline constexpr wchar_t buttonHover[] = L"DesktopExtension.ButtonHover";
} // namespace dx
