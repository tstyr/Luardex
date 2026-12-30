# Standalone C++ tests. The application project requires the Windows SDK and a resource compiler.
cmake_minimum_required(VERSION 3.26)
project(LuardexPortableTests LANGUAGES CXX)
enable_testing()
set(CMAKE_CXX_EXTENSIONS OFF)

option(LUARDEX_SANITIZE "Run portable tests with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8 /EHsc)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()
if(LUARDEX_SANITIZE)
  if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    message(FATAL_ERROR "The portable sanitizer build requires GCC or Clang on Linux")
  endif()
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

set(src "${CMAKE_CURRENT_SOURCE_DIR}/../../src")
function(scenario name)
  add_executable(${name} ${ARGN})
  target_compile_features(${name} PRIVATE cxx_std_20)
  target_include_directories(${name} PRIVATE "${src}")
  add_test(NAME ${name} COMMAND ${name})
endfunction()

# Reuse the Windows scenarios and their production sources, without a precompiled header.
scenario(debug-appearance-values ../AppearanceValuesScenario.cpp)
scenario(debug-frame-probe ../FrameProbeScenario.cpp)
scenario(debug-konami ../KonamiScenario.cpp)
scenario(notice-timing ../NoticeTimingScenario.cpp)
scenario(tray-registry ../TrayRegistryScenario.cpp)
scenario(launcher-tiles LauncherTilesScenario.cpp)
target_include_directories(launcher-tiles BEFORE PRIVATE tiles)
scenario(capsule-motion ../CapsuleMotionScenario.cpp
  "${src}/graphics/capsule_motion.cpp" "${src}/graphics/capsule_trace.cpp")
scenario(panel-motion ../PanelMotionScenario.cpp "${src}/graphics/panel_motion.cpp")
scenario(settings-layout ../SettingsLayoutScenario.cpp "${src}/app/tool/settings_layout.cpp")

# The corresponding integration tests also need WinRT or a plugin process.
scenario(taskbar-transaction TaskbarTransactionScenario.cpp)
scenario(update-rules UpdateRulesScenario.cpp "${src}/update/semver.cpp" "${src}/update/package_path.cpp")
scenario(plugin-counters PluginCountersScenario.cpp)
scenario(stopwatch StopwatchScenario.cpp)

scenario(widget-arrange ../WidgetArrangeScenario.cpp)
target_include_directories(widget-arrange BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/geometry")
