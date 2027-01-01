#pragma once
// Makes the controls of one page of the settings and lists its rows, from top to bottom.
#include "app/app.h"
#include "app/tool/settings_pane.h"

namespace dx {
// The rows of a page, in the pane of the settings or in that of the store.
struct App::SettingsPageBuilder {
    App& app;
    SettingsPane& pane;
    std::vector<SettingsRow>& rows;
    HWND& filterEdit; // Where the box that searches or filters the plugins is kept.
    HWND kept{};      // The box of the store, when its page is made again around it.
    const HWND body=pane.window;
    using Kind=SettingsColumns;

    HWND label(std::wstring_view text,SettingsText style=SettingsText::body,int id=0);
    HWND action(std::wstring_view text,int id);
    void add(Kind columns,std::vector<HWND> controls,bool grouped=true,int height=0);
    void group(const wchar_t* name);
    void card();
    void footnote(std::wstring_view value,int id=0);
    void text(std::wstring_view value,std::wstring_view under={},int id=0,int height=0,
        SettingsText style=SettingsText::body);
    void value(const wchar_t* name,std::wstring_view what,int id=0,int captionId=0);
    HWND commandButton(std::wstring_view caption,int id);
    void command(const wchar_t* name,const wchar_t* caption,int id);
    HWND primaryButton(std::wstring_view caption,int id,bool ready);
    void choice(const wchar_t* name,std::wstring_view caption,int id);
    void toggle(const wchar_t* name,int id,bool active,std::wstring_view under={},int underId=0);
    HWND edit(const std::wstring& value,int id);
    void segments(const wchar_t* name,std::initializer_list<HWND> controls);
    HWND selected(const wchar_t* name,int id,bool active);
    void sliderRow(const wchar_t* name,int id,int low,int high,int value,const wchar_t* unit);

    // The pages: settings_pages.cpp.
    void launcherSettings();
    void general();
    void setup();   // setup_pages.cpp, as the next.
    void startup();
    void ownScenes(); // app_scenes.cpp
    void appearance();
    void bar();
    void dock();
    void wallpaper();
    void widgets();
    void widgetLook(const wchar_t* name,int widget,const WidgetPlacement& look);
    void media();
    void notifications();
    void weather();
    void monitor();
    void shortcuts();
    void performance();
    void recovery();
    void debug();
    void about();
    void updates();
    static std::wstring checkedTime(long long seconds);
    void releaseNotes(const std::wstring& notes);

    // The page of the plugins, with the store: settings_plugin_pages.cpp.
    void pluginSettings(const PluginManifest& manifest);
    void settingsFields(const PluginSettings& definition,const std::vector<PluginValue>& values);
    void pluginWidget(const std::wstring& plugin,const PluginWidget& widget);
    void pluginDetail(const std::wstring& id,const PluginManifest& manifest);
    void fetchProgress();
    void pluginGallery();
    std::wstring categoryLabel(std::wstring_view category) const;
    HWND pill(std::wstring_view caption,int id,bool active);
    void storeCard(const PluginGalleryRow& each,bool large,PluginTrustTier tier,bool free);
    void pluginFromGitHub();
    void store();
    void plugins();
};
} // namespace dx
