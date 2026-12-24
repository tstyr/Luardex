# The official sample plugins. Built by the application's own tests, and on their own against an extracted SDK:
#   cmake -S samples/plugins -B build -DLUARDEX_SDK=<sdk folder>
#   cmake --build build --config Release
#   cmake --install build --config Release --prefix dist      (dist/<sample> is one plugin folder)
cmake_minimum_required(VERSION 3.21)
project(LuardexSamplePlugins LANGUAGES CXX)

set(LUARDEX_SDK "" CACHE PATH "Path to the Luardex SDK directory containing cpp/")
set(sample_sdk "${LUARDEX_SDK}")
if(NOT sample_sdk)
  # In the SDK archive the samples sit inside sdk/; in the repository sdk/ is two folders up.
  foreach(candidate "${CMAKE_CURRENT_SOURCE_DIR}/.." "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")
    if(EXISTS "${candidate}/cpp/luardex_plugin.h")
      set(sample_sdk "${candidate}")
      break()
    endif()
  endforeach()
endif()
if(NOT EXISTS "${sample_sdk}/cpp/luardex_plugin.h")
  message(FATAL_ERROR "Set LUARDEX_SDK to an extracted, versioned Luardex SDK.")
endif()

# luardex_sample(<folder> <program> [libraries...]): one plugin in its own folder beside its plugin.json.
function(luardex_sample folder program)
  add_executable(${program} ${folder}/main.cpp)
  target_compile_features(${program} PRIVATE cxx_std_20)
  target_include_directories(${program} PRIVATE "${sample_sdk}/cpp")
  target_compile_definitions(${program} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_compile_options(${program} PRIVATE /W4 /permissive- /utf-8 /EHsc)
  set_property(TARGET ${program} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_link_libraries(${program} PRIVATE windowsapp user32 ${ARGN})
  set_target_properties(${program} PROPERTIES RUNTIME_OUTPUT_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/${folder}/$<CONFIG>")
  # Every build, not only when the program is relinked: an edit to plugin.json alone must arrive too.
  add_custom_target(${program}Manifest ALL COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/${folder}/plugin.json" "$<TARGET_FILE_DIR:${program}>")
  add_dependencies(${program}Manifest ${program})
  install(TARGETS ${program} RUNTIME DESTINATION ${folder})
  install(FILES ${folder}/plugin.json DESTINATION ${folder})
  # Inside the application's build each sample is also run the way its author would check it.
  if(BUILD_TESTING AND TARGET LuardexPluginTool)
    add_test(NAME plugin-sample-${folder} COMMAND LuardexPluginTool smoke --plugin-dir
      "${CMAKE_CURRENT_BINARY_DIR}/${folder}/$<CONFIG>")
    set_tests_properties(plugin-sample-${folder} PROPERTIES TIMEOUT 60)
  endif()
endfunction()

luardex_sample(clock LuardexClockPlugin)
luardex_sample(system-monitor LuardexSystemMonitorPlugin)
luardex_sample(gpu-monitor LuardexGpuMonitorPlugin pdh)
luardex_sample(media-control LuardexMediaControlPlugin)
luardex_sample(pomodoro LuardexPomodoroPlugin)
luardex_sample(hydration LuardexHydrationPlugin)
luardex_sample(pc-status LuardexPcStatusPlugin)

# A quick action through the SDK and the host, with the plugin asking for a redraw while it answers.
if(BUILD_TESTING AND TARGET LuardexPluginTool)
  add_test(NAME plugin-quick-action-sample COMMAND LuardexPluginTool smoke --plugin-dir
    "${CMAKE_CURRENT_BINARY_DIR}/pomodoro/$<CONFIG>" --quick-action toggle)
  set_tests_properties(plugin-quick-action-sample PROPERTIES TIMEOUT 60)
endif()
