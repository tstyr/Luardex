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
  src/app/main.cpp
  src/app/panels/media.cpp src/app/panels/media_wave.cpp src/app/panels/control_center.cpp src/app/panels/wallpaper_panel.cpp
  src/app/panels/panel_content.cpp src/app/panels/mixer_panel.cpp
  src/app/panels/plugin_panel.cpp
  src/app/tool/search.cpp
  src/app/tool/settings_commands.cpp
  src/app/tool/tool_window.cpp
  src/app/bar/tray_ui.cpp
  src/app/dock/dock_ui.cpp
  src/app/dock/dock_space.cpp
  src/app/panels/calendar_ui.cpp
  src/app/panels/dropdown.cpp
  src/app/panels/weather_ui.cpp
  src/app/tool/app_grid.cpp
  src/app/tool/launcher_actions.cpp
  src/app/tool/launcher_backdrop.cpp
  src/app/tool/launcher_icons.cpp
  src/app/tool/launcher_screen.cpp
  src/app/tool/settings_pane.cpp
  src/app/tool/update_settings.cpp
  src/app/tool/settings_layout.cpp src/core/data_profile.cpp src/core/storage.cpp src/recovery/recovery.cpp src/recovery/recovery_journal.cpp
  src/desktop/window_tracker.cpp src/desktop/wallpaper.cpp src/services/audio_endpoint.cpp src/services/audio_mixer.cpp
  src/services/privacy_shield.cpp src/services/mic_monitor.cpp
  src/services/services.cpp src/services/config.cpp src/services/display_topology.cpp src/services/theme_pack.cpp src/services/media_session.cpp src/services/ime_status.cpp
  src/services/notifications.cpp src/services/app_catalog.cpp src/services/metrics.cpp src/services/weather.cpp src/services/launcher_usage.cpp
  src/desktop/widget.cpp src/desktop/widget_picture.cpp src/graphics/design.cpp src/graphics/capsule_motion.cpp src/graphics/capsule_trace.cpp src/graphics/panel_motion.cpp src/graphics/glass.cpp src/graphics/icon_images.cpp
  src/services/wifi.cpp src/app/panels/list_pane.cpp src/app/panels/network_page.cpp src/app/panels/output_page.cpp
  src/services/bluetooth.cpp src/app/panels/bluetooth_page.cpp
  src/services/system_data.cpp src/services/audio_spectrum.cpp src/services/history.cpp src/app/panels/notice_view.cpp src/app/panels/notice_pane.cpp src/graphics/thumbnails.cpp src/services/config_effects.cpp src/services/tray_apps.cpp src/services/tray_icon_render.cpp src/services/tray_registry.cpp
  src/graphics/crossfade.cpp src/graphics/motion_stage.cpp src/graphics/wave.cpp src/services/media_source.cpp
  src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp
  src/plugins/plugin_values.cpp src/plugins/plugin_manager.cpp src/app/tool/plugin_settings.cpp src/app/tool/plugin_search.cpp src/app/bar/plugin_bar.cpp
  src/plugins/plugin_view.cpp src/app/panels/plugin_view_pane.cpp src/app/panels/plugin_field.cpp src/app/panels/plugin_widgets.cpp src/app/panels/plugin_widget_edit.cpp src/app/panels/widget_panel.cpp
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
  add_executable(SettingsLayoutScenario tests/SettingsLayoutScenario.cpp src/app/tool/settings_layout.cpp)
  target_compile_features(SettingsLayoutScenario PRIVATE cxx_std_20)
  target_compile_options(SettingsLayoutScenario PRIVATE /W4 /EHsc)
  set_property(TARGET SettingsLayoutScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME settings-layout COMMAND SettingsLayoutScenario)
  if(LUARDEX_SANITIZE)
    add_executable(SanitizerScenario tests/SanitizerScenario.cpp)
    add_test(NAME sanitizer-reports COMMAND SanitizerScenario)
    set_tests_properties(sanitizer-reports PROPERTIES PASS_REGULAR_EXPRESSION "heap-use-after-free")
  endif()
  add_executable(SettingChoicesScenario tests/SettingChoicesScenario.cpp)
  target_compile_features(SettingChoicesScenario PRIVATE cxx_std_20)
  target_compile_definitions(SettingChoicesScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(SettingChoicesScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET SettingChoicesScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME setting-choices COMMAND SettingChoicesScenario)
  add_executable(RedrawHoldScenario tests/RedrawHoldScenario.cpp)
  target_include_directories(RedrawHoldScenario PRIVATE src)
  target_compile_features(RedrawHoldScenario PRIVATE cxx_std_20)
  target_compile_definitions(RedrawHoldScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(RedrawHoldScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET RedrawHoldScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(RedrawHoldScenario PRIVATE user32 gdi32)
  add_test(NAME redraw-hold COMMAND RedrawHoldScenario)
  set_tests_properties(redraw-hold PROPERTIES TIMEOUT 30)
  add_executable(KonamiScenario tests/KonamiScenario.cpp)
  target_compile_features(KonamiScenario PRIVATE cxx_std_20)
  target_compile_options(KonamiScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET KonamiScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME debug-konami COMMAND KonamiScenario)
  add_executable(FrameProbeScenario tests/FrameProbeScenario.cpp)
  target_compile_features(FrameProbeScenario PRIVATE cxx_std_20)
  target_compile_options(FrameProbeScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET FrameProbeScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME debug-frame-probe COMMAND FrameProbeScenario)
  add_executable(AppearanceValuesScenario tests/AppearanceValuesScenario.cpp)
  target_include_directories(AppearanceValuesScenario PRIVATE src)
  target_compile_features(AppearanceValuesScenario PRIVATE cxx_std_20)
  target_compile_options(AppearanceValuesScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET AppearanceValuesScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME debug-appearance-values COMMAND AppearanceValuesScenario)
  set_tests_properties(settings-layout PROPERTIES TIMEOUT 30)

  add_executable(LauncherLayoutScenario tests/LauncherLayoutScenario.cpp)
  target_compile_features(LauncherLayoutScenario PRIVATE cxx_std_20)
  target_compile_definitions(LauncherLayoutScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(LauncherLayoutScenario PRIVATE /W4 /utf-8 /EHsc)
  target_link_libraries(LauncherLayoutScenario PRIVATE user32)
  add_test(NAME launcher-layout COMMAND LauncherLayoutScenario)

  add_executable(LauncherPagesScenario tests/LauncherPagesScenario.cpp src/app/tool/launcher_backdrop.cpp src/graphics/design.cpp)
  target_include_directories(LauncherPagesScenario PRIVATE src)
  target_compile_features(LauncherPagesScenario PRIVATE cxx_std_20)
  target_compile_definitions(LauncherPagesScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(LauncherPagesScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET LauncherPagesScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(LauncherPagesScenario PRIVATE windowsapp user32 gdi32 gdiplus d2d1 dwrite dwmapi shell32 ole32 uuid windowscodecs)
  add_test(NAME launcher-pages COMMAND LauncherPagesScenario)
  set_tests_properties(launcher-pages PROPERTIES TIMEOUT 60)

  add_executable(DockSpaceScenario tests/DockSpaceScenario.cpp src/app/dock/dock_space.cpp)
  target_compile_features(DockSpaceScenario PRIVATE cxx_std_20)
  target_compile_definitions(DockSpaceScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(DockSpaceScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET DockSpaceScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME dock-space COMMAND DockSpaceScenario)
  set_tests_properties(dock-space PROPERTIES TIMEOUT 30)

  add_executable(WeatherScenario tests/WeatherScenario.cpp)
  target_compile_features(WeatherScenario PRIVATE cxx_std_20)
  target_compile_definitions(WeatherScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WeatherScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET WeatherScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WeatherScenario PRIVATE user32)
  add_test(NAME weather-values COMMAND WeatherScenario)
  set_tests_properties(weather-values PROPERTIES TIMEOUT 30)

  add_executable(WindowEventsScenario tests/WindowEventsScenario.cpp src/desktop/window_tracker.cpp)
  target_compile_features(WindowEventsScenario PRIVATE cxx_std_20)
  target_compile_definitions(WindowEventsScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WindowEventsScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET WindowEventsScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WindowEventsScenario PRIVATE user32 shell32 ole32 uuid dwmapi)
  add_test(NAME window-events COMMAND WindowEventsScenario)
  set_tests_properties(window-events PROPERTIES TIMEOUT 60)
  add_executable(VideoDeviceScenario tests/VideoDeviceScenario.cpp src/desktop/wallpaper.cpp)
  target_compile_features(VideoDeviceScenario PRIVATE cxx_std_20)
  target_compile_definitions(VideoDeviceScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(VideoDeviceScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET VideoDeviceScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(VideoDeviceScenario PRIVATE user32 shell32 shlwapi ole32 oleaut32 uuid dwmapi d3d11 dxgi dxguid mfplat mfuuid mf gdiplus gdi32)
  add_test(NAME video-device COMMAND VideoDeviceScenario)
  set_tests_properties(video-device PROPERTIES TIMEOUT 90)
  add_executable(SearchLogicScenario tests/SearchLogicScenario.cpp)
  target_compile_features(SearchLogicScenario PRIVATE cxx_std_20)
  target_compile_definitions(SearchLogicScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(SearchLogicScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET SearchLogicScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME search-logic COMMAND SearchLogicScenario)
  set_tests_properties(search-logic PROPERTIES TIMEOUT 30)
  add_executable(LifetimeScenario WIN32 tests/LifetimeScenario.cpp)
  target_compile_features(LifetimeScenario PRIVATE cxx_std_20)
  target_compile_definitions(LifetimeScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(LifetimeScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET LifetimeScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(LifetimeScenario PRIVATE user32 shell32)
  add_test(NAME startup-release COMMAND LifetimeScenario release)
  add_test(NAME exit-wait COMMAND LifetimeScenario exit)
  add_test(NAME start-priority COMMAND LifetimeScenario priority)
  add_test(NAME background-threads COMMAND LifetimeScenario background)
  set_tests_properties(startup-release exit-wait start-priority background-threads PROPERTIES TIMEOUT 30)

  add_executable(WindowScenario WIN32 tests/WindowScenario.cpp src/graphics/glass.cpp)
  target_compile_features(WindowScenario PRIVATE cxx_std_20)
  target_compile_definitions(WindowScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WindowScenario PRIVATE /W4 /utf-8)
  set_property(TARGET WindowScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WindowScenario PRIVATE user32 shell32 gdi32)
  add_test(NAME window-geometry COMMAND WindowScenario check-geometry "${CMAKE_CURRENT_BINARY_DIR}/geometry-$<CONFIG>.txt")

  add_executable(SurfacePlateScenario tests/SurfacePlateScenario.cpp src/graphics/glass.cpp)
  target_include_directories(SurfacePlateScenario PRIVATE src)
  target_compile_features(SurfacePlateScenario PRIVATE cxx_std_20)
  target_compile_definitions(SurfacePlateScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(SurfacePlateScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET SurfacePlateScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(SurfacePlateScenario PRIVATE user32 shell32 gdi32)
  add_test(NAME surface-plates COMMAND SurfacePlateScenario)
  set_tests_properties(surface-plates PROPERTIES TIMEOUT 30)

  add_executable(CapsuleMotionScenario tests/CapsuleMotionScenario.cpp src/graphics/capsule_motion.cpp src/graphics/capsule_trace.cpp)
  target_compile_features(CapsuleMotionScenario PRIVATE cxx_std_20)
  target_compile_options(CapsuleMotionScenario PRIVATE /W4 /EHsc)
  set_property(TARGET CapsuleMotionScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME capsule-motion COMMAND CapsuleMotionScenario)
  set_tests_properties(capsule-motion PROPERTIES TIMEOUT 30)

  add_executable(PanelMotionScenario tests/PanelMotionScenario.cpp src/graphics/panel_motion.cpp)
  target_compile_features(PanelMotionScenario PRIVATE cxx_std_20)
  target_compile_options(PanelMotionScenario PRIVATE /W4 /EHsc)
  set_property(TARGET PanelMotionScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME panel-motion COMMAND PanelMotionScenario)
  set_tests_properties(panel-motion PROPERTIES TIMEOUT 30)

  add_executable(NoticeTimingScenario tests/NoticeTimingScenario.cpp)
  target_include_directories(NoticeTimingScenario PRIVATE src)
  target_compile_features(NoticeTimingScenario PRIVATE cxx_std_20)
  target_compile_definitions(NoticeTimingScenario PRIVATE NOMINMAX)
  target_compile_options(NoticeTimingScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET NoticeTimingScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME notice-timing COMMAND NoticeTimingScenario)
  set_tests_properties(notice-timing PROPERTIES TIMEOUT 30)
  # A successful compile can still leave Ninja unaware of changes to headers. Use a small translation
  # unit with a direct project include so the check works without touching any source or rebuilding.
  if(CMAKE_GENERATOR STREQUAL "Ninja Multi-Config" AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    add_test(NAME ninja-header-dependencies COMMAND "${CMAKE_MAKE_PROGRAM}" -t deps
      "CMakeFiles/NoticeTimingScenario.dir/$<CONFIG>/tests/NoticeTimingScenario.cpp.obj")
    set_tests_properties(ninja-header-dependencies PROPERTIES PASS_REGULAR_EXPRESSION "notice_timing[.]h" TIMEOUT 15)
  endif()

  add_executable(TypographyScenario tests/TypographyScenario.cpp src/graphics/design.cpp)
  target_compile_features(TypographyScenario PRIVATE cxx_std_20)
  target_compile_definitions(TypographyScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(TypographyScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET TypographyScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(TypographyScenario PRIVATE user32 gdi32 gdiplus d2d1 dwrite)
  add_test(NAME typography COMMAND TypographyScenario)
  set_tests_properties(typography PROPERTIES TIMEOUT 30)

  add_executable(MotionScenario tests/MotionScenario.cpp src/graphics/motion_stage.cpp src/graphics/design.cpp)
  target_include_directories(MotionScenario PRIVATE src)
  target_compile_features(MotionScenario PRIVATE cxx_std_20)
  target_compile_definitions(MotionScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(MotionScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET MotionScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(MotionScenario PRIVATE user32 gdi32 gdiplus d2d1 dwrite dwmapi)
  add_test(NAME motion COMMAND MotionScenario)
  set_tests_properties(motion PROPERTIES TIMEOUT 30)

  # The built-in widgets, on a desktop of the test's own.
  add_executable(BuiltInWidgetScenario tests/BuiltInWidgetScenario.cpp src/desktop/widget.cpp
    src/desktop/widget_picture.cpp src/graphics/motion_stage.cpp src/graphics/design.cpp src/resources/app.manifest)
  target_include_directories(BuiltInWidgetScenario PRIVATE src)
  target_compile_features(BuiltInWidgetScenario PRIVATE cxx_std_20)
  target_compile_definitions(BuiltInWidgetScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(BuiltInWidgetScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET BuiltInWidgetScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(BuiltInWidgetScenario PRIVATE user32 gdi32 gdiplus d2d1 dwrite dwmapi)
  add_test(NAME built-in-widgets COMMAND BuiltInWidgetScenario)
  set_tests_properties(built-in-widgets PROPERTIES TIMEOUT 30)

  add_executable(IconImageScenario tests/IconImageScenario.cpp src/graphics/icon_images.cpp src/app/tool/launcher_icons.cpp)
  target_include_directories(IconImageScenario PRIVATE src)
  target_compile_features(IconImageScenario PRIVATE cxx_std_20)
  target_compile_definitions(IconImageScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(IconImageScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET IconImageScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(IconImageScenario PRIVATE user32 shell32 ole32 uuid gdi32 gdiplus comctl32 windowscodecs cabinet)
  add_test(NAME icon-image COMMAND IconImageScenario)
  set_tests_properties(icon-image PROPERTIES TIMEOUT 30)

  add_executable(RefreshDelayScenario tests/RefreshDelayScenario.cpp)
  target_include_directories(RefreshDelayScenario PRIVATE src)
  target_compile_features(RefreshDelayScenario PRIVATE cxx_std_20)
  target_compile_definitions(RefreshDelayScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(RefreshDelayScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET RefreshDelayScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME refresh-delay COMMAND RefreshDelayScenario)
  set_tests_properties(refresh-delay PROPERTIES TIMEOUT 30)

  add_executable(NoticeViewScenario tests/NoticeViewScenario.cpp src/app/panels/notice_view.cpp)
  target_compile_features(NoticeViewScenario PRIVATE cxx_std_20)
  target_compile_definitions(NoticeViewScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(NoticeViewScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET NoticeViewScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME notice-view COMMAND NoticeViewScenario)
  set_tests_properties(notice-view PROPERTIES TIMEOUT 30)

  add_executable(IconCacheScenario tests/IconCacheScenario.cpp)
  target_include_directories(IconCacheScenario PRIVATE src)
  target_compile_features(IconCacheScenario PRIVATE cxx_std_20)
  target_compile_definitions(IconCacheScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(IconCacheScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET IconCacheScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(IconCacheScenario PRIVATE user32)
  add_test(NAME icon-cache COMMAND IconCacheScenario)
  set_tests_properties(icon-cache PROPERTIES TIMEOUT 30)

  add_executable(AppNameScenario tests/AppNameScenario.cpp src/services/app_catalog.cpp src/core/data_profile.cpp src/core/storage.cpp)
  target_include_directories(AppNameScenario PRIVATE src)
  target_compile_features(AppNameScenario PRIVATE cxx_std_20)
  target_compile_definitions(AppNameScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(AppNameScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET AppNameScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(AppNameScenario PRIVATE user32 shell32 ole32 uuid propsys)
  add_test(NAME app-name COMMAND AppNameScenario)
  set_tests_properties(app-name PROPERTIES TIMEOUT 60)

  add_executable(MediaPanelScenario tests/MediaPanelScenario.cpp src/graphics/wave.cpp src/graphics/glass.cpp
    src/services/audio_spectrum.cpp src/services/media_source.cpp src/services/app_catalog.cpp src/core/data_profile.cpp src/core/storage.cpp)
  target_include_directories(MediaPanelScenario PRIVATE src)
  target_compile_features(MediaPanelScenario PRIVATE cxx_std_20)
  target_compile_definitions(MediaPanelScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(MediaPanelScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET MediaPanelScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(MediaPanelScenario PRIVATE user32 shell32 ole32 uuid propsys gdi32 dwmapi)
  add_test(NAME media-panel COMMAND MediaPanelScenario)
  set_tests_properties(media-panel PROPERTIES TIMEOUT 30)

  add_executable(RecoveryJournalScenario tests/RecoveryJournalScenario.cpp src/recovery/recovery_journal.cpp)
  target_compile_features(RecoveryJournalScenario PRIVATE cxx_std_20)
  target_compile_definitions(RecoveryJournalScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(RecoveryJournalScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET RecoveryJournalScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME recovery-journal COMMAND RecoveryJournalScenario "${CMAKE_CURRENT_BINARY_DIR}/Testing/RecoveryJournal/$<CONFIG>")
  set_tests_properties(recovery-journal PROPERTIES TIMEOUT 30)

  add_executable(GuardScenario tests/GuardScenario.cpp src/core/data_profile.cpp src/core/storage.cpp src/recovery/recovery.cpp src/recovery/recovery_journal.cpp)
  target_compile_features(GuardScenario PRIVATE cxx_std_20)
  target_compile_definitions(GuardScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(GuardScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET GuardScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(GuardScenario PRIVATE user32 shell32 ole32 uuid)
  add_test(NAME recovery-guard-restart COMMAND GuardScenario --restart)
  add_test(NAME recovery-session-end COMMAND GuardScenario --session-end)
  set_tests_properties(recovery-guard-restart recovery-session-end PROPERTIES TIMEOUT 30)

  add_executable(DataScenario tests/DataScenario.cpp src/services/system_data.cpp src/services/audio_mixer.cpp
    src/services/app_catalog.cpp src/core/data_profile.cpp src/core/storage.cpp)
  target_compile_features(DataScenario PRIVATE cxx_std_20)
  target_compile_definitions(DataScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(DataScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET DataScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(DataScenario PRIVATE user32 shell32 shlwapi ole32 oleaut32 uuid windowsapp runtimeobject iphlpapi pdh dxva2 propsys gdi32 advapi32 version)

  add_executable(AudioMixerScenario tests/AudioMixerScenario.cpp src/services/audio_mixer.cpp
    src/services/app_catalog.cpp src/core/data_profile.cpp src/core/storage.cpp)
  target_include_directories(AudioMixerScenario PRIVATE src)
  target_compile_features(AudioMixerScenario PRIVATE cxx_std_20)
  target_compile_definitions(AudioMixerScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(AudioMixerScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET AudioMixerScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(AudioMixerScenario PRIVATE user32 shell32 shlwapi ole32 uuid propsys gdi32 advapi32 version)
  add_test(NAME audio-mixer COMMAND AudioMixerScenario)
  set_tests_properties(audio-mixer PROPERTIES TIMEOUT 60)

  add_executable(MicMonitorScenario tests/MicMonitorScenario.cpp src/services/mic_monitor.cpp
    src/services/privacy_shield.cpp src/core/data_profile.cpp src/core/storage.cpp)
  target_include_directories(MicMonitorScenario PRIVATE src)
  target_compile_features(MicMonitorScenario PRIVATE cxx_std_20)
  target_compile_definitions(MicMonitorScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(MicMonitorScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET MicMonitorScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(MicMonitorScenario PRIVATE user32 shell32 ole32 uuid propsys advapi32 windowsapp)
  add_test(NAME mic-monitor COMMAND MicMonitorScenario)
  set_tests_properties(mic-monitor PROPERTIES TIMEOUT 60)

  add_executable(AudioOutputScenario tests/AudioOutputScenario.cpp src/services/audio_mixer.cpp
    src/services/app_catalog.cpp src/core/data_profile.cpp src/core/storage.cpp)
  target_include_directories(AudioOutputScenario PRIVATE src)
  target_compile_features(AudioOutputScenario PRIVATE cxx_std_20)
  target_compile_definitions(AudioOutputScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(AudioOutputScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET AudioOutputScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(AudioOutputScenario PRIVATE user32 shell32 shlwapi ole32 uuid propsys gdi32 advapi32 version)
  add_test(NAME audio-output COMMAND AudioOutputScenario)
  set_tests_properties(audio-output PROPERTIES TIMEOUT 60)

  add_executable(ConfigScenario tests/ConfigScenario.cpp src/core/data_profile.cpp src/core/storage.cpp
    src/services/config.cpp src/services/display_topology.cpp src/services/history.cpp src/services/config_effects.cpp src/services/launcher_usage.cpp)
  target_compile_features(ConfigScenario PRIVATE cxx_std_20)
  target_compile_definitions(ConfigScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(ConfigScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET ConfigScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(ConfigScenario PRIVATE user32 shell32 ole32 oleaut32 uuid windowsapp runtimeobject crypt32)
  add_executable(WallpaperScenario tests/WallpaperScenario.cpp src/graphics/thumbnails.cpp)
  target_compile_features(WallpaperScenario PRIVATE cxx_std_20)
  target_compile_definitions(WallpaperScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WallpaperScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET WallpaperScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WallpaperScenario PRIVATE windowscodecs user32 gdi32 msimg32 shell32 ole32 uuid windowsapp runtimeobject)
  add_test(NAME wallpaper-library COMMAND WallpaperScenario "${CMAKE_CURRENT_BINARY_DIR}/Testing/Wallpapers/$<CONFIG>")

  add_test(NAME config-data COMMAND ConfigScenario "${CMAKE_CURRENT_BINARY_DIR}/Testing/ConfigScenario/$<CONFIG>")

  add_test(NAME config-profile-isolation COMMAND ConfigScenario
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/ConfigProfiles/$<CONFIG>" --profiles)
  set_tests_properties(window-geometry config-data config-profile-isolation PROPERTIES TIMEOUT 30)

  add_executable(TrayAppScenario tests/TrayAppScenario.cpp src/services/tray_apps.cpp src/services/tray_icon_render.cpp src/services/tray_registry.cpp)
  target_compile_features(TrayAppScenario PRIVATE cxx_std_20)
  target_compile_definitions(TrayAppScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(TrayAppScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET TrayAppScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(TrayAppScenario PRIVATE uiautomationcore ole32 oleaut32 msimg32 shell32 user32 gdi32 advapi32 propsys uuid windowscodecs)
  add_test(NAME tray-apps COMMAND TrayAppScenario --self-test)
  set_tests_properties(tray-apps PROPERTIES TIMEOUT 30)

  add_executable(TrayRegistryScenario tests/TrayRegistryScenario.cpp)
  target_include_directories(TrayRegistryScenario PRIVATE src)
  target_compile_features(TrayRegistryScenario PRIVATE cxx_std_20)
  target_compile_definitions(TrayRegistryScenario PRIVATE NOMINMAX)
  target_compile_options(TrayRegistryScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET TrayRegistryScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME tray-registry COMMAND TrayRegistryScenario)
  set_tests_properties(tray-registry PROPERTIES TIMEOUT 30)

  add_executable(ControlInputScenario tests/ControlInputScenario.cpp src/graphics/glass.cpp
    src/services/ime_status.cpp src/resources/app.manifest)
  target_compile_features(ControlInputScenario PRIVATE cxx_std_20)
  target_compile_definitions(ControlInputScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(ControlInputScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET ControlInputScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(ControlInputScenario PRIVATE user32 comctl32 gdi32 imm32 ole32 oleaut32 uuid uiautomationcore)
  add_test(NAME control-input COMMAND ControlInputScenario)
  set_tests_properties(control-input PROPERTIES TIMEOUT 30)

  add_executable(ControlCenterScenario tests/ControlCenterScenario.cpp)
  target_include_directories(ControlCenterScenario PRIVATE src)
  target_compile_features(ControlCenterScenario PRIVATE cxx_std_20)
  target_compile_definitions(ControlCenterScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(ControlCenterScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET ControlCenterScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(ControlCenterScenario PRIVATE user32 ole32)
  add_test(NAME control-center COMMAND ControlCenterScenario)
  set_tests_properties(control-center PROPERTIES TIMEOUT 30)

  add_executable(AccessibilityScenario tests/AccessibilityScenario.cpp src/app/accessibility.cpp)
  target_compile_features(AccessibilityScenario PRIVATE cxx_std_20)
  target_compile_definitions(AccessibilityScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(AccessibilityScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET AccessibilityScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(AccessibilityScenario PRIVATE user32 comctl32 oleacc uiautomationcore ole32 oleaut32 uuid)
  add_test(NAME accessibility COMMAND AccessibilityScenario)
  set_tests_properties(accessibility PROPERTIES TIMEOUT 30)

  # Interactive, driven by tests/hardware/Measure-SettingsLifetime.ps1. Never open settings on CI.
  add_executable(SettingsLifetimeScenario tests/hardware/SettingsLifetimeScenario.cpp)
  target_include_directories(SettingsLifetimeScenario PRIVATE src)
  target_compile_features(SettingsLifetimeScenario PRIVATE cxx_std_20)
  target_compile_definitions(SettingsLifetimeScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(SettingsLifetimeScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET SettingsLifetimeScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(SettingsLifetimeScenario PRIVATE user32 ole32 uiautomationcore uuid)

  add_executable(WifiScenario tests/WifiScenario.cpp src/services/wifi.cpp)
  target_include_directories(WifiScenario PRIVATE src)
  target_compile_features(WifiScenario PRIVATE cxx_std_20)
  target_compile_definitions(WifiScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WifiScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET WifiScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WifiScenario PRIVATE user32 ole32)
  add_test(NAME wifi COMMAND WifiScenario)
  set_tests_properties(wifi PROPERTIES TIMEOUT 120)

  add_executable(BluetoothScenario tests/BluetoothScenario.cpp src/services/bluetooth.cpp)
  target_include_directories(BluetoothScenario PRIVATE src)
  target_compile_features(BluetoothScenario PRIVATE cxx_std_20)
  target_compile_definitions(BluetoothScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(BluetoothScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET BluetoothScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(BluetoothScenario PRIVATE windowsapp user32 ole32 propsys)
  add_test(NAME bluetooth COMMAND BluetoothScenario)
  set_tests_properties(bluetooth PROPERTIES TIMEOUT 60)

  add_executable(TaskbarPeekScenario tests/TaskbarPeekScenario.cpp)
  target_compile_features(TaskbarPeekScenario PRIVATE cxx_std_20)
  target_compile_definitions(TaskbarPeekScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(TaskbarPeekScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET TaskbarPeekScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_test(NAME taskbar-peek COMMAND TaskbarPeekScenario)
  set_tests_properties(taskbar-peek PROPERTIES TIMEOUT 30)
  # Plugin host and manager checks, and the sample plugins.
  add_executable(PluginScenario tests/PluginScenario.cpp src/plugins/plugin_manifest.cpp
    src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp src/plugins/plugin_view.cpp src/plugins/plugin_manager.cpp
    src/plugins/plugin_values.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_link_libraries(PluginScenario PRIVATE shell32 ole32 uuid bcrypt)
  add_executable(PluginTestProcess tests/PluginTestProcess.cpp)
  # Per-plugin measurement, stopping and the CPU cap, with the same test plugin.
  add_executable(PluginMetricsScenario tests/PluginMetricsScenario.cpp src/plugins/plugin_manifest.cpp
    src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_manager.cpp src/plugins/plugin_values.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_link_libraries(PluginMetricsScenario PRIVATE shell32 ole32 uuid bcrypt)
  add_dependencies(PluginMetricsScenario PluginTestProcess)
  add_test(NAME plugin-metrics COMMAND PluginMetricsScenario $<TARGET_FILE:PluginTestProcess>
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginMetrics/$<CONFIG>")
  set_tests_properties(plugin-metrics PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
  # The automatic restart of a plugin that stopped, and the protections plugins are started with.
  add_executable(PluginRecoveryScenario tests/PluginRecoveryScenario.cpp src/plugins/plugin_manifest.cpp
    src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_manager.cpp src/plugins/plugin_values.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_link_libraries(PluginRecoveryScenario PRIVATE shell32 ole32 uuid bcrypt)
  add_dependencies(PluginRecoveryScenario PluginTestProcess)
  add_test(NAME plugin-recovery COMMAND PluginRecoveryScenario $<TARGET_FILE:PluginTestProcess>
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginRecovery/$<CONFIG>")
  set_tests_properties(plugin-recovery PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
  # Enabled plugins that wait without a process until something needs them.
  add_executable(PluginOnDemandScenario tests/PluginOnDemandScenario.cpp src/plugins/plugin_manifest.cpp
    src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_manager.cpp src/plugins/plugin_values.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_link_libraries(PluginOnDemandScenario PRIVATE shell32 ole32 uuid bcrypt)
  add_dependencies(PluginOnDemandScenario PluginTestProcess)
  add_test(NAME plugin-on-demand COMMAND PluginOnDemandScenario $<TARGET_FILE:PluginTestProcess>
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginOnDemand/$<CONFIG>")
  set_tests_properties(plugin-on-demand PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
  # Plugin packages: install, update, removal and refusals. No plugin is started.
  add_executable(PluginPackageScenario tests/PluginPackageScenario.cpp src/plugins/plugin_package.cpp
    src/plugins/plugin_package_work.cpp
    src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp src/plugins/plugin_values.cpp)
  target_link_libraries(PluginPackageScenario PRIVATE LuardexUpdateCore bcrypt)
  add_test(NAME plugin-package COMMAND PluginPackageScenario
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginPackage/$<CONFIG>")
  set_tests_properties(plugin-package PROPERTIES TIMEOUT 60)
  # The symbols names and descriptions may carry: the application and the tool agree. No plugin is started.
  add_executable(PluginTextScenario tests/PluginTextScenario.cpp src/plugins/plugin_package.cpp
    src/plugins/plugin_package_work.cpp
    src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp src/plugins/plugin_values.cpp)
  target_link_libraries(PluginTextScenario PRIVATE LuardexUpdateCore bcrypt)
  add_dependencies(PluginTextScenario LuardexPluginTool)
  add_test(NAME plugin-text COMMAND PluginTextScenario "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginText/$<CONFIG>"
    $<TARGET_FILE:LuardexPluginTool> "${CMAKE_CURRENT_SOURCE_DIR}")
  set_tests_properties(plugin-text PROPERTIES TIMEOUT 90)
  # The list of published plugins (docs/plugin-registry.md). Nothing goes to the network.
  add_executable(PluginRegistryScenario tests/PluginRegistryScenario.cpp ${LUARDEX_PLUGIN_REGISTRY_SOURCES}
    src/plugins/plugin_package.cpp src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp
    src/plugins/plugin_values.cpp)
  target_link_libraries(PluginRegistryScenario PRIVATE LuardexUpdateCore bcrypt ws2_32)
  add_test(NAME plugin-registry COMMAND PluginRegistryScenario
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginRegistry/$<CONFIG>" "${CMAKE_CURRENT_SOURCE_DIR}")
  set_tests_properties(plugin-registry PROPERTIES TIMEOUT 120)
  # What the plugin page says about the list and in what order, and the stand-in of the screen checks.
  add_executable(PluginGalleryScenario tests/PluginGalleryScenario.cpp tests/gallery/GalleryStandIn.cpp
    ${LUARDEX_PLUGIN_REGISTRY_SOURCES} src/plugins/plugin_gallery.cpp src/plugins/plugin_package.cpp
    src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp src/plugins/plugin_values.cpp
    src/plugins/plugin_view.cpp)
  target_link_libraries(PluginGalleryScenario PRIVATE LuardexUpdateCore bcrypt)
  add_test(NAME plugin-gallery COMMAND PluginGalleryScenario
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginGallery/$<CONFIG>")
  set_tests_properties(plugin-gallery PROPERTIES TIMEOUT 60)
  # The scripts that build the list, in Windows PowerShell and, where there is one, in PowerShell 7 as well. The
  # packaging of the official samples is tried too, where the plugin tool is built.
  set(registry_packaging)
  if(TARGET LuardexPluginTool)
    set(registry_packaging -BuildDirectory "${CMAKE_CURRENT_BINARY_DIR}" -Configuration $<CONFIG>)
  endif()
  find_program(LUARDEX_PWSH pwsh)
  set(registry_shells registry-build powershell)
  if(LUARDEX_PWSH)
    list(APPEND registry_shells registry-build-pwsh "${LUARDEX_PWSH}")
  endif()
  while(registry_shells)
    list(POP_FRONT registry_shells registry_test registry_shell)
    add_test(NAME ${registry_test} COMMAND ${registry_shell} -NoProfile -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/registry/Test-Registry.ps1"
      -Work "${CMAKE_CURRENT_BINARY_DIR}/Testing/${registry_test}/$<CONFIG>" ${registry_packaging})
    set_tests_properties(${registry_test} PROPERTIES TIMEOUT 300)
  endwhile()
  # The views plugins describe: parsing, limits, the SDK builder and layout.
  add_executable(PluginViewScenario tests/PluginViewScenario.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_protocol.cpp)
  add_test(NAME plugin-view COMMAND PluginViewScenario)
  set_tests_properties(plugin-view PROPERTIES TIMEOUT 60)
  # Arranging the widgets: snapping, undo and redo, and displays of other scales. It has no window.
  add_executable(WidgetArrangeScenario tests/WidgetArrangeScenario.cpp)
  add_test(NAME widget-arrange COMMAND WidgetArrangeScenario)
  set_tests_properties(widget-arrange PROPERTIES TIMEOUT 60)
  add_executable(LuardexHelloPlugin samples/plugins/hello/main.cpp)
  add_executable(LuardexCounterPlugin samples/plugins/counter/main.cpp)
  # The templates of the SDK, built with its CMake helper and run by the plugin tool as their authors would do it:
  # once with the smoke run, and once with the script that comes with each. They are not part of the application.
  set(LUARDEX_TOOL OFF)
  if(TARGET LuardexPluginTool)
    set(LUARDEX_TOOL LuardexPluginTool)
    # The application leaves a wrong preview out without a word, so the tool is what has to say it.
    add_test(NAME plugin-tool-preview COMMAND ${CMAKE_COMMAND} "-DTOOL=$<TARGET_FILE:LuardexPluginTool>"
      "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginPreview/$<CONFIG>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/PluginPreviewTool.cmake")
    set_tests_properties(plugin-tool-preview PROPERTIES TIMEOUT 60)
  endif()
  include(sdk/cmake/LuardexPlugin.cmake)
  luardex_add_plugin(LuardexTopbarPlugin DIRECTORY sdk/templates/cpp-topbar SCRIPT test.json DESTINATION OFF
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/Testing/TopbarSample/$<CONFIG>" TEST_NAME plugin-topbar-sample)
  luardex_add_plugin(LuardexPanelPlugin DIRECTORY sdk/templates/cpp-panel SCRIPT test.json DESTINATION OFF
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/Testing/PanelSample/$<CONFIG>" TEST_NAME plugin-panel-sample)
  luardex_add_plugin(LuardexWidgetPlugin DIRECTORY sdk/templates/cpp-widgets SCRIPT test.json DESTINATION OFF
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/Testing/WidgetSample/$<CONFIG>" TEST_NAME plugin-widget-sample)
  luardex_add_plugin(LuardexSearchPlugin DIRECTORY sdk/templates/cpp-search SCRIPT test.json DESTINATION OFF
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/Testing/SearchSample/$<CONFIG>" TEST_NAME plugin-search-sample)
  # What authors build on: the values of the SDK against what the application sends, the event names in the
  # schema and the documents, scripts that fit and scripts that do not, and new plugins from the templates.
  add_executable(PluginAuthoringScenario tests/PluginAuthoringScenario.cpp src/tools/plugin_run.cpp
    src/tools/plugin_script.cpp src/tools/plugin_drawing.cpp src/tools/plugin_scaffold.cpp
    src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp
    src/plugins/plugin_view.cpp src/plugins/plugin_values.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_link_libraries(PluginAuthoringScenario PRIVATE shell32 ole32 uuid bcrypt)
  add_dependencies(PluginAuthoringScenario LuardexTopbarPluginManifest LuardexWidgetPluginManifest
    LuardexPanelPluginManifest LuardexSearchPluginManifest PluginTestProcess)
  add_test(NAME plugin-authoring COMMAND PluginAuthoringScenario "${CMAKE_CURRENT_SOURCE_DIR}"
    $<TARGET_FILE_DIR:LuardexTopbarPlugin> $<TARGET_FILE_DIR:LuardexWidgetPlugin> $<TARGET_FILE_DIR:LuardexPanelPlugin>
    $<TARGET_FILE_DIR:LuardexSearchPlugin> $<TARGET_FILE:PluginTestProcess>
    "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginAuthoring/$<CONFIG>")
  # Like the checks of the samples, it holds plugins to the time limits of the app.
  set_tests_properties(plugin-authoring PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE)
  # An SDK without the tool beside it, and an SDK packaged from sources without history. It configures and builds a
  # template as an author would, so it needs Visual Studio 2022.
  if(TARGET LuardexPluginTool)
    add_test(NAME plugin-author COMMAND powershell -NoProfile -ExecutionPolicy Bypass
      -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/Plugin-Author.ps1" -CMake "${CMAKE_COMMAND}" -CTest "${CMAKE_CTEST_COMMAND}"
      -Tool $<TARGET_FILE:LuardexPluginTool> -Work "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginAuthor/$<CONFIG>")
    set_tests_properties(plugin-author PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE) # It compiles: not beside timed tests.
  endif()
  foreach(plugin_target PluginScenario PluginOnDemandScenario PluginMetricsScenario PluginPackageScenario PluginRegistryScenario PluginViewScenario
      PluginTextScenario PluginGalleryScenario
      PluginAuthoringScenario PluginRecoveryScenario
      WidgetArrangeScenario PluginTestProcess LuardexHelloPlugin LuardexCounterPlugin)
    target_compile_features(${plugin_target} PRIVATE cxx_std_20)
    target_compile_definitions(${plugin_target} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(${plugin_target} PRIVATE /W4 /permissive- /utf-8 /EHsc)
    set_property(TARGET ${plugin_target} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    target_link_libraries(${plugin_target} PRIVATE windowsapp user32)
  endforeach()
  foreach(plugin_program PluginTestProcess LuardexHelloPlugin LuardexCounterPlugin)
    target_include_directories(${plugin_program} PRIVATE sdk/cpp)
  endforeach()
  # Built against the SDK headers from before capability negotiation, to show old plugins still run.
  add_executable(LuardexFrozenPlugin tests/plugins/FrozenSdkPlugin.cpp)
  target_compile_features(LuardexFrozenPlugin PRIVATE cxx_std_20)
  target_compile_definitions(LuardexFrozenPlugin PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(LuardexFrozenPlugin PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET LuardexFrozenPlugin PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_include_directories(LuardexFrozenPlugin PRIVATE tests/plugins/sdk-v0)
  target_link_libraries(LuardexFrozenPlugin PRIVATE windowsapp user32)
  add_dependencies(PluginScenario PluginTestProcess LuardexHelloPlugin LuardexCounterPlugin LuardexFrozenPlugin)
  add_test(NAME plugin-host COMMAND PluginScenario $<TARGET_FILE:PluginTestProcess>
    $<TARGET_FILE:LuardexHelloPlugin> $<TARGET_FILE:LuardexCounterPlugin>
    "${CMAKE_CURRENT_SOURCE_DIR}/samples/plugins" "${CMAKE_CURRENT_BINARY_DIR}/Testing/Plugins/$<CONFIG>"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/plugins/fixtures/v0" $<TARGET_FILE:LuardexFrozenPlugin>)
  # It waits on real timeouts and restarts. COST starts the longest tests first when they run in parallel.
  set_tests_properties(plugin-host PROPERTIES TIMEOUT 120 COST 30)

  # The clock, monitor, weather and calendar samples: what each shows at a size, dates and time zones.
  add_executable(WidgetSampleScenario tests/WidgetSampleScenario.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_protocol.cpp)
  target_compile_features(WidgetSampleScenario PRIVATE cxx_std_20)
  target_compile_definitions(WidgetSampleScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WidgetSampleScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET WidgetSampleScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WidgetSampleScenario PRIVATE windowsapp user32 advapi32)
  target_include_directories(WidgetSampleScenario PRIVATE sdk/cpp)
  luardex_use_precompiled(WidgetSampleScenario)
  add_test(NAME widget-sample COMMAND WidgetSampleScenario)
  set_tests_properties(widget-sample PROPERTIES TIMEOUT 180 COST 10)
  add_test(NAME widget-sample-sizes COMMAND WidgetSampleScenario sizes)
  set_tests_properties(widget-sample-sizes PROPERTIES TIMEOUT 300 COST 20)
  # These build hundreds of thousands of small objects. Under AddressSanitizer most of their time goes into the stack
  # it records for each allocation, so only two frames are kept: the same errors are found, six times as fast.
  if(LUARDEX_SANITIZE)
    set_property(TEST plugin-view widget-sample widget-sample-sizes APPEND PROPERTY ENVIRONMENT "ASAN_OPTIONS=malloc_context_size=2")
  endif()
  # The weather and calendar samples end with the application too.
  add_test(NAME plugin-sample-shutdown-widgets COMMAND PluginSampleShutdownScenario
    $<TARGET_FILE_DIR:LuardexWeatherPlugin> $<TARGET_FILE_DIR:LuardexCalendarPlugin>)
  set_tests_properties(plugin-sample-shutdown-widgets PROPERTIES TIMEOUT 90)

  # The official sample plugins, each smoke-tested, and the logic inside them.
  add_subdirectory(samples/plugins samples)
  add_executable(PluginSamplesScenario tests/PluginSamplesScenario.cpp)
  target_compile_features(PluginSamplesScenario PRIVATE cxx_std_20)
  target_compile_definitions(PluginSamplesScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(PluginSamplesScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET PluginSamplesScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(PluginSamplesScenario PRIVATE windowsapp)
  add_test(NAME plugin-sample-logic COMMAND PluginSamplesScenario)
  set_tests_properties(plugin-sample-logic PROPERTIES TIMEOUT 60)
  # The music sample: reading .lrc files, when its views are drawn again, and what the host would draw of them.
  add_executable(MusicSampleScenario tests/MusicSampleScenario.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_protocol.cpp)
  target_include_directories(MusicSampleScenario PRIVATE src sdk/cpp)
  target_compile_features(MusicSampleScenario PRIVATE cxx_std_20)
  target_compile_definitions(MusicSampleScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(MusicSampleScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET MusicSampleScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(MusicSampleScenario PRIVATE windowsapp)
  add_test(NAME music-sample COMMAND MusicSampleScenario)
  set_tests_properties(music-sample PROPERTIES TIMEOUT 120)
  # The application closes without hiding what a plugin shows; each sample has to end all the same.
  add_executable(PluginSampleShutdownScenario tests/PluginSampleShutdownScenario.cpp
    src/plugins/plugin_manifest.cpp src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp
    src/plugins/plugin_view.cpp src/plugins/plugin_values.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_compile_features(PluginSampleShutdownScenario PRIVATE cxx_std_20)
  target_compile_definitions(PluginSampleShutdownScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(PluginSampleShutdownScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET PluginSampleShutdownScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(PluginSampleShutdownScenario PRIVATE windowsapp user32 shell32 ole32 uuid bcrypt)
  add_dependencies(PluginSampleShutdownScenario LuardexWeatherPluginManifest LuardexCalendarPluginManifest)
  set(sample_folders)
  foreach(sample LuardexClockPlugin LuardexSystemMonitorPlugin LuardexGpuMonitorPlugin
      LuardexMediaControlPlugin LuardexPomodoroPlugin LuardexHydrationPlugin LuardexPcStatusPlugin
      LuardexFileSearchPlugin
      LuardexNotesPlugin LuardexTodoPlugin LuardexGitHubPlugin)
    list(APPEND sample_folders "$<TARGET_FILE_DIR:${sample}>")
    add_dependencies(PluginSampleShutdownScenario ${sample}Manifest)
  endforeach()
  add_test(NAME plugin-sample-shutdown COMMAND PluginSampleShutdownScenario ${sample_folders})
  set_tests_properties(plugin-sample-shutdown PROPERTIES TIMEOUT 90 RESOURCE_LOCK "notes-data;todo-data")
  # The file search sample: what it computes, and its two ways of searching against stand-ins.
  add_executable(FileSearchScenario tests/FileSearchScenario.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_protocol.cpp)
  target_compile_features(FileSearchScenario PRIVATE cxx_std_20)
  target_compile_definitions(FileSearchScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(FileSearchScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET FileSearchScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(FileSearchScenario PRIVATE windowsapp user32 shell32 ole32 oleaut32 uuid advapi32)
  target_include_directories(FileSearchScenario PRIVATE sdk/cpp)
  luardex_use_precompiled(FileSearchScenario)
  add_test(NAME file-search-logic COMMAND FileSearchScenario logic)
  add_test(NAME file-search-backends COMMAND FileSearchScenario backends)
  set_tests_properties(file-search-logic file-search-backends PROPERTIES TIMEOUT 60)

  # The notes, to-do and GitHub samples: their files, their widgets, and when GitHub would be asked. Nothing
  # goes to the network.
  add_executable(DeskSampleScenario tests/DeskSampleScenario.cpp src/plugins/plugin_view.cpp
    src/plugins/plugin_protocol.cpp)
  target_compile_features(DeskSampleScenario PRIVATE cxx_std_20)
  target_compile_definitions(DeskSampleScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(DeskSampleScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET DeskSampleScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(DeskSampleScenario PRIVATE windowsapp user32)
  target_include_directories(DeskSampleScenario PRIVATE sdk/cpp)
  luardex_use_precompiled(DeskSampleScenario)
  foreach(part notes todo github github-end)
    add_test(NAME desk-sample-${part} COMMAND DeskSampleScenario ${part}
      "${CMAKE_CURRENT_BINARY_DIR}/Testing/DeskSamples/$<CONFIG>/${part}")
    set_tests_properties(desk-sample-${part} PROPERTIES TIMEOUT 60)
  endforeach()
  # The programs themselves, ending with something they could not save. Each runs from a copy under its folder.
  foreach(part notes todo)
    set(program LuardexNotesPlugin)
    if(part STREQUAL "todo")
      set(program LuardexTodoPlugin)
    endif()
    add_dependencies(DeskSampleScenario ${program})
    add_test(NAME desk-sample-${part}-end COMMAND DeskSampleScenario ${part}-end
      "${CMAKE_CURRENT_BINARY_DIR}/Testing/DeskSamples/$<CONFIG>/${part}-end" "$<TARGET_FILE:${program}>")
    set_tests_properties(desk-sample-${part}-end PROPERTIES TIMEOUT 60)
  endforeach()
  # The requests of the GitHub sample against a stand-in on the loopback address.
  add_executable(GitHubHttpScenario tests/GitHubHttpScenario.cpp)
  target_compile_features(GitHubHttpScenario PRIVATE cxx_std_20)
  target_compile_definitions(GitHubHttpScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(GitHubHttpScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET GitHubHttpScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(GitHubHttpScenario PRIVATE windowsapp winhttp ws2_32)
  target_include_directories(GitHubHttpScenario PRIVATE sdk/cpp)
  add_test(NAME desk-sample-github-http COMMAND GitHubHttpScenario)
  set_tests_properties(desk-sample-github-http PROPERTIES TIMEOUT 60)

  # Where a plugin keeps its files: what the application and LuardexPluginTool give it, and what the samples carry over.
  add_executable(PluginDataScenario tests/PluginDataScenario.cpp src/plugins/plugin_manifest.cpp
    src/plugins/plugin_protocol.cpp src/plugins/plugin_host.cpp src/plugins/plugin_view.cpp src/plugins/plugin_manager.cpp
    src/plugins/plugin_values.cpp src/core/storage.cpp src/core/data_profile.cpp)
  target_compile_features(PluginDataScenario PRIVATE cxx_std_20)
  target_compile_definitions(PluginDataScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(PluginDataScenario PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET PluginDataScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(PluginDataScenario PRIVATE windowsapp user32 shell32 ole32 uuid bcrypt)
  target_include_directories(PluginDataScenario PRIVATE sdk/cpp)
  luardex_use_precompiled(PluginDataScenario)
  add_dependencies(PluginDataScenario LuardexPluginTool LuardexFrozenPlugin LuardexNotesPluginManifest
    LuardexTodoPluginManifest LuardexGitHubPluginManifest)
  add_test(NAME plugin-data COMMAND PluginDataScenario "${CMAKE_CURRENT_BINARY_DIR}/Testing/PluginData/$<CONFIG>"
    $<TARGET_FILE:LuardexPluginTool> $<TARGET_FILE:LuardexFrozenPlugin> $<TARGET_FILE_DIR:LuardexNotesPlugin>
    $<TARGET_FILE_DIR:LuardexTodoPlugin> $<TARGET_FILE_DIR:LuardexGitHubPlugin>
    "${CMAKE_CURRENT_SOURCE_DIR}/samples/plugins/notes/test.json")
  set_tests_properties(plugin-data PROPERTIES TIMEOUT 120)

  # The small tests that include few headers stay out, and so do the sample plugins: they are built the way
  # a plugin author builds them.
  luardex_use_precompiled(SettingChoicesScenario DockSpaceScenario SearchLogicScenario WeatherScenario WindowEventsScenario VideoDeviceScenario WindowScenario
    SurfacePlateScenario TypographyScenario MotionScenario IconImageScenario LauncherPagesScenario NoticeViewScenario RecoveryJournalScenario
    GuardScenario DataScenario ConfigScenario WallpaperScenario TrayAppScenario ControlInputScenario TaskbarPeekScenario
    PluginScenario PluginOnDemandScenario PluginViewScenario PluginMetricsScenario PluginPackageScenario PluginTextScenario PluginRegistryScenario PluginSamplesScenario
    PluginGalleryScenario
    PluginSampleShutdownScenario PluginAuthoringScenario AppNameScenario MediaPanelScenario AudioMixerScenario MicMonitorScenario WifiScenario
    AccessibilityScenario PluginRecoveryScenario WidgetArrangeScenario)

  # The pictures of the built-in widgets. Give the program a directory to look at them.
  add_executable(WidgetVisualScenario tests/WidgetVisualScenario.cpp src/desktop/widget_picture.cpp src/graphics/design.cpp
    src/resources/app.manifest)
  target_include_directories(WidgetVisualScenario PRIVATE src)
  target_compile_features(WidgetVisualScenario PRIVATE cxx_std_20)
  target_compile_definitions(WidgetVisualScenario PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(WidgetVisualScenario PRIVATE /W4 /utf-8 /EHsc)
  set_property(TARGET WidgetVisualScenario PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(WidgetVisualScenario PRIVATE user32 gdi32 gdiplus d2d1 dwrite dwmapi)
  add_test(NAME widget-visual COMMAND WidgetVisualScenario)
  set_tests_properties(widget-visual PROPERTIES TIMEOUT 60)
endif()



# Update, installer and packaging targets (docs/distribution.md).
add_subdirectory(src/update)
