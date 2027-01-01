cmake_minimum_required(VERSION 4.2)
project(DesktopExtension VERSION 0.1.0 LANGUAGES CXX RC)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
include_directories(src)
# C++/WinRT writes the full path of the source file next to every error it throws, so a program built on
# someone's PC would carry the name of their user folder. For all targets: its headers must agree on it.
add_compile_definitions(WINRT_NO_SOURCE_LOCATION)
include(cmake/LuardexSanitize.cmake)
include(cmake/LuardexVersion.cmake)
include(cmake/LuardexPrecompiled.cmake)
add_executable(DesktopExtension WIN32
  src/app/accessibility.cpp
  src/app/app_accessibility.cpp
  src/app/app_controls.cpp
  src/app/app_display.cpp
  src/app/app_lifecycle.cpp
  src/app/app_messages.cpp
  src/app/app_wallpaper.cpp
  src/app/bar/bar.cpp
  src/app/bar/live_capsule.cpp
  src/app/panels/activity_page.cpp
  src/app/panels/widget_raise.cpp
  src/app/panels/welcome_page.cpp
  src/app/app_scenes.cpp
  src/app/tool/setup_pages.cpp
  src/app/main.cpp
  src/app/panels/media.cpp src/app/panels/media_wave.cpp src/app/panels/control_center.cpp src/app/panels/wallpaper_panel.cpp
  src/app/panels/panel_content.cpp src/app/panels/mixer_panel.cpp
  src/app/panels/plugin_panel.cpp
  src/app/tool/search.cpp
  src/app/tool/settings_commands.cpp
  src/app/tool/tool_window.cpp
  src/app/bar/tray_ui.cpp
  src/app/dock/dock_ui.cpp
  src/app/dock/dock_drag.cpp
  src/app/dock/dock_drawing.cpp
  src/app/dock/dock_files.cpp
  src/app/dock/dock_icons.cpp
  src/app/dock/dock_preview.cpp
  src/app/dock/dock_visibility.cpp
  src/app/dock/dock_space.cpp
  src/app/panels/calendar_ui.cpp
  src/app/panels/dropdown.cpp
  src/app/panels/weather_ui.cpp
  src/app/tool/app_grid.cpp
  src/app/tool/app_grid_draw.cpp
  src/app/tool/app_grid_fades.cpp
  src/app/tool/app_grid_sections.cpp
  src/app/tool/launcher_actions.cpp
  src/app/tool/launcher_backdrop.cpp
  src/app/tool/launcher_icons.cpp
  src/app/tool/launcher_screen.cpp
  src/app/tool/launcher_screen_backdrop.cpp
  src/app/tool/launcher_screen_draw.cpp
  src/app/tool/launcher_screen_icons.cpp
  src/app/tool/launcher_screen_input.cpp
  src/app/tool/launcher_screen_motion.cpp
  src/app/tool/launcher_trace.cpp
  src/app/tool/settings_pane.cpp
  src/app/tool/settings_choices.cpp
  src/app/tool/settings_drawing.cpp
  src/app/tool/settings_pages.cpp
  src/app/tool/settings_plugin_pages.cpp
  src/app/tool/store_window.cpp
  src/app/tool/update_settings.cpp
  src/app/tool/settings_layout.cpp src/core/data_profile.cpp src/core/storage.cpp src/recovery/recovery.cpp src/recovery/recovery_journal.cpp
  src/desktop/window_tracker.cpp src/desktop/wallpaper.cpp src/services/audio_endpoint.cpp src/services/audio_mixer.cpp
  src/services/privacy_shield.cpp src/services/mic_monitor.cpp
  src/services/services.cpp src/services/config.cpp src/services/display_topology.cpp src/services/theme_pack.cpp src/services/own_scene.cpp src/services/startup_entry.cpp src/services/media_session.cpp src/services/ime_status.cpp
  src/services/notifications.cpp src/services/app_catalog.cpp src/services/metrics.cpp src/services/weather.cpp src/services/launcher_usage.cpp
  src/desktop/widget.cpp src/desktop/widget_picture.cpp src/graphics/design.cpp src/graphics/capsule_motion.cpp src/graphics/capsule_trace.cpp src/graphics/panel_motion.cpp src/graphics/glass.cpp src/graphics/icon_images.cpp
  src/services/wifi.cpp src/app/panels/list_pane.cpp src/app/panels/network_page.cpp src/app/panels/output_page.cpp
  src/services/bluetooth.cpp src/app/panels/bluetooth_page.cpp
  src/services/system_data.cpp src/services/audio_spectrum.cpp src/services/history.cpp src/app/panels/notice_view.cpp src/app/panels/notice_pane.cpp src/graphics/thumbnails.cpp src/services/config_effects.cpp src/services/tray_apps.cpp src/services/tray_icon_render.cpp src/services/tray_registry.cpp
  src/graphics/crossfade.cpp src/graphics/motion_stage.cpp src/graphics/wave.cpp src/services/media_source.cpp
  src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp
  src/plugins/plugin_values.cpp src/plugins/plugin_manager.cpp src/plugins/plugin_manager_requests.cpp src/app/tool/plugin_settings.cpp src/app/tool/plugin_search.cpp src/app/bar/plugin_bar.cpp
  src/plugins/plugin_view.cpp src/app/panels/plugin_view_pane.cpp src/app/panels/plugin_field.cpp src/app/panels/plugin_widgets.cpp src/app/panels/plugin_widget_edit.cpp src/app/panels/widget_panel.cpp
  src/app/panels/widget_stacks.cpp src/app/panels/widget_view.cpp src/app/panels/widget_drafts.cpp src/app/panels/widget_drag.cpp
  src/plugins/plugin_package.cpp src/plugins/plugin_package_work.cpp src/app/tool/plugin_packages.cpp
  src/app/debug/plugin_view_window.cpp
  src/app/debug/debug_menu.cpp src/app/debug/animation_window.cpp src/app/debug/components_window.cpp src/app/debug/appearance_window.cpp
  src/resources/app.rc src/resources/app.manifest)
target_compile_features(DesktopExtension PRIVATE cxx_std_20)
target_compile_definitions(DesktopExtension PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(DesktopExtension PRIVATE /W4 /permissive- /utf-8 /EHsc)
set_property(TARGET DesktopExtension PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# The target keeps its internal name; the shipped file is Luardex.exe.
set_target_properties(DesktopExtension PROPERTIES OUTPUT_NAME Luardex)
target_link_libraries(DesktopExtension PRIVATE
  user32 shell32 shlwapi dwmapi ole32 oleaut32 uuid gdi32 gdiplus comctl32
  comdlg32 imm32 advapi32 propsys windowsapp runtimeobject d3d11 dxgi mf mfplat mfuuid
  urlmon wtsapi32 winhttp iphlpapi psapi d2d1 dwrite pdh crypt32 windowscodecs dxva2 uxtheme uiautomationcore oleacc msimg32 bcrypt version cabinet)
# Plugin packages and the update state (src/update); only the parts that are used are linked in.
target_link_libraries(DesktopExtension PRIVATE LuardexUpdateCore)
luardex_system_libraries_only(DesktopExtension)
luardex_use_precompiled(DesktopExtension)


option(LUARDEX_BUILD_PLUGIN_TOOL "Build the standalone plugin validation CLI" ON)
if(LUARDEX_BUILD_PLUGIN_TOOL)
  add_executable(LuardexPluginTool src/tools/plugin_tool.cpp src/tools/plugin_run.cpp src/tools/plugin_script.cpp
    src/tools/plugin_drawing.cpp src/tools/plugin_scaffold.cpp src/plugins/plugin_manifest.cpp
    src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp src/plugins/plugin_values.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_package.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_compile_features(LuardexPluginTool PRIVATE cxx_std_20)
  target_compile_definitions(LuardexPluginTool PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(LuardexPluginTool PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET LuardexPluginTool PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  # The plugin package is the update package's archive format.
  target_link_libraries(LuardexPluginTool PRIVATE LuardexUpdateCore windowsapp user32 shell32 ole32 uuid bcrypt)
  luardex_use_precompiled(LuardexPluginTool)
endif()

# The list of published plugins (docs/plugin-registry.md) and the gallery that shows it.
set(LUARDEX_PLUGIN_REGISTRY_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/plugins/plugin_registry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/plugins/github_store.cpp)
target_sources(DesktopExtension PRIVATE ${LUARDEX_PLUGIN_REGISTRY_SOURCES} src/plugins/plugin_gallery.cpp
  src/plugins/plugin_gallery_source.cpp src/app/tool/plugin_gallery_page.cpp)

# For checking the screens of the gallery by hand: the same application, with a stand-in in place of the list and
# the packages (tests/gallery). Built only when asked for by name; nothing that is shipped can reach it.
get_target_property(gallery_qa_sources DesktopExtension SOURCES)
list(FILTER gallery_qa_sources EXCLUDE REGEX "plugin_gallery_source\\.cpp$")
add_executable(LuardexGalleryQa WIN32 EXCLUDE_FROM_ALL ${gallery_qa_sources} tests/gallery/GalleryStandIn.cpp)
foreach(property COMPILE_FEATURES COMPILE_DEFINITIONS COMPILE_OPTIONS LINK_LIBRARIES LINK_OPTIONS MSVC_RUNTIME_LIBRARY
    INCLUDE_DIRECTORIES)
  get_target_property(value DesktopExtension ${property})
  if(value)
    set_property(TARGET LuardexGalleryQa PROPERTY ${property} "${value}")
  endif()
endforeach()
luardex_use_precompiled(LuardexGalleryQa)

include(CTest)
if(BUILD_TESTING)
  include(cmake/LuardexTests.cmake)
endif()



# Update, installer and packaging targets (docs/distribution.md).
add_subdirectory(src/update)
