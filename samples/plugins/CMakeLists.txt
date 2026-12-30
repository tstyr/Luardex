# The official sample plugins. Built by the application's own tests, and on their own against an extracted SDK:
#   cmake -S samples/plugins -B build -DLUARDEX_SDK=<sdk folder>
#   cmake --build build --config Release
#   cmake --install build --config Release --prefix dist      (dist/<sample> is one plugin folder)
cmake_minimum_required(VERSION 3.21)
project(LuardexSamplePlugins LANGUAGES CXX)

set(LUARDEX_SDK "" CACHE PATH "Path to the Luardex SDK directory containing cpp/ and cmake/")
set(sample_sdk "${LUARDEX_SDK}")
if(NOT sample_sdk)
  # In the SDK archive the samples sit inside sdk/; in the repository sdk/ is two folders up.
  foreach(candidate "${CMAKE_CURRENT_SOURCE_DIR}/.." "${CMAKE_CURRENT_SOURCE_DIR}/../../sdk")
    if(EXISTS "${candidate}/cmake/LuardexPlugin.cmake")
      set(sample_sdk "${candidate}")
      break()
    endif()
  endforeach()
endif()
if(NOT EXISTS "${sample_sdk}/cmake/LuardexPlugin.cmake")
  message(FATAL_ERROR "Set LUARDEX_SDK to an extracted Luardex SDK, 0.15.0-preview.1 or later.")
endif()
include("${sample_sdk}/cmake/LuardexPlugin.cmake")

# luardex_sample(<folder> <program> [libraries...]): one plugin in its own folder beside its plugin.json. Where the
# tool is there, each is run the way its author would check it, and with test.json if the folder has one.
function(luardex_sample folder program)
  set(more)
  if(ARGN)
    list(APPEND more LIBRARIES ${ARGN})
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${folder}/test.json")
    list(APPEND more SCRIPT test.json)
  endif()
  luardex_add_plugin(${program} DIRECTORY ${folder} OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${folder}/$<CONFIG>"
    DESTINATION ${folder} TEST_NAME plugin-sample-${folder} ${more})
endfunction()

luardex_sample(clock LuardexClockPlugin)
luardex_sample(weather LuardexWeatherPlugin)
luardex_sample(calendar LuardexCalendarPlugin)
luardex_sample(system-monitor LuardexSystemMonitorPlugin)
luardex_sample(gpu-monitor LuardexGpuMonitorPlugin pdh)
luardex_sample(media-control LuardexMediaControlPlugin shell32 ole32)
luardex_sample(pomodoro LuardexPomodoroPlugin)
luardex_sample(hydration LuardexHydrationPlugin)
luardex_sample(pc-status LuardexPcStatusPlugin)
luardex_sample(file-search LuardexFileSearchPlugin)
luardex_sample(notes LuardexNotesPlugin)
luardex_sample(todo LuardexTodoPlugin)
luardex_sample(github LuardexGitHubPlugin winhttp)
luardex_sample(stopwatch LuardexStopwatchPlugin)
luardex_sample(workspace-bridge LuardexWorkspaceBridgePlugin)
luardex_sample(everything-search LuardexEverythingSearchPlugin)
luardex_sample(obs-status LuardexObsStatusPlugin)
# The three AI usage samples share the headers in ai-usage-common, which is no plugin of its own.
luardex_sample(ai-usage-claude LuardexAiUsageClaudePlugin)
luardex_sample(ai-usage-codex LuardexAiUsageCodexPlugin)
luardex_sample(ai-usage-antigravity LuardexAiUsageAntigravityPlugin)

# A quick action through the SDK and the host, with the plugin asking for a redraw while it answers.
if(BUILD_TESTING AND TARGET LuardexPluginTool)
  add_test(NAME plugin-quick-action-sample COMMAND LuardexPluginTool smoke --plugin-dir
    "${CMAKE_CURRENT_BINARY_DIR}/pomodoro/$<CONFIG>" --quick-action toggle)
  set_tests_properties(plugin-quick-action-sample PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
endif()

# LuardexPluginTool gives each run a data folder of its own. These two still start without what an earlier build left
# in "data" beside the built program.
# The tests of one folder start the same program over that data, so they are not run at the same time.
foreach(kept_sample notes todo)
  if(TEST plugin-sample-${kept_sample}-script)
    add_test(NAME plugin-sample-${kept_sample}-clean COMMAND ${CMAKE_COMMAND} -E rm -rf
      "${CMAKE_CURRENT_BINARY_DIR}/${kept_sample}/$<CONFIG>/data")
    set_tests_properties(plugin-sample-${kept_sample}-clean PROPERTIES FIXTURES_SETUP ${kept_sample}-data)
    set_tests_properties(plugin-sample-${kept_sample}-script PROPERTIES FIXTURES_REQUIRED ${kept_sample}-data)
    set_tests_properties(plugin-sample-${kept_sample} plugin-sample-${kept_sample}-clean
      plugin-sample-${kept_sample}-script PROPERTIES RESOURCE_LOCK ${kept_sample}-data)
  endif()
endforeach()

# The AI usage samples read what the tools of the user who runs them have written into the home folder. A test gives
# them a home folder that does not exist instead, so that it shows the same on every PC and nothing of the user's is
# read or printed. A second run of each is given a made-up quota.json as its data folder.
set(ai_usage_home "${CMAKE_CURRENT_BINARY_DIR}/ai-usage-home")
foreach(service claude codex antigravity)
  set(ai_usage_tests)
  foreach(candidate plugin-sample-ai-usage-${service} plugin-sample-ai-usage-${service}-script)
    if(TEST ${candidate})
      list(APPEND ai_usage_tests ${candidate})
    endif()
  endforeach()
  if(BUILD_TESTING AND TARGET LuardexPluginTool)
    string(SUBSTRING ${service} 0 1 initial)
    string(SUBSTRING ${service} 1 -1 rest)
    string(TOUPPER ${initial} initial)
    add_test(NAME plugin-sample-ai-usage-${service}-quota COMMAND LuardexPluginTool test --plugin-dir
      "$<TARGET_FILE_DIR:LuardexAiUsage${initial}${rest}Plugin>" --script
      "${CMAKE_CURRENT_SOURCE_DIR}/ai-usage-${service}/quota.test.json" --data-dir
      "${CMAKE_CURRENT_SOURCE_DIR}/ai-usage-common/fixtures/quota" --show)
    set_tests_properties(plugin-sample-ai-usage-${service}-quota PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
    list(APPEND ai_usage_tests plugin-sample-ai-usage-${service}-quota)
  endif()
  if(ai_usage_tests)
    set_tests_properties(${ai_usage_tests} PROPERTIES ENVIRONMENT
      "USERPROFILE=${ai_usage_home};CLAUDE_CONFIG_DIR=${ai_usage_home}/.claude;CODEX_HOME=${ai_usage_home}/.codex")
  endif()
endforeach()
