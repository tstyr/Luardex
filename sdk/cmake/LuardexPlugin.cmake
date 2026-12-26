# Builds a Luardex plugin. Needs CMake 3.21 and Visual C++ x64.
#
#   include("${LUARDEX_SDK}/cmake/LuardexPlugin.cmake")
#   luardex_add_plugin(MyPlugin SCRIPT test.json)
#
# luardex_add_plugin(<program>
#     [SOURCES <files>...]      Default: main.cpp.
#     [LIBRARIES <libs>...]     Besides those that the SDK needs.
#     [DIRECTORY <folder>]      Where the sources, plugin.json and the script are. Default: this folder.
#     [OUTPUT <folder>]         The folder of the built plugin, for each configuration. Default: <program>/<config>
#                               in the build folder. It has the program and plugin.json, and can be run as it is.
#     [DESTINATION <folder>]    Where cmake --install puts the two, below the prefix. Default: the prefix itself.
#                               OFF: they are not installed.
#     [SCRIPT <file>]           A script for "LuardexPluginTool test".
#     [TEST_NAME <name>])       Default: the program. The tests are <name> and <name>-script.
#
# "entry" in plugin.json has to be <program>.exe; anything else ends the configuration, before a build that would
# only fail when the plugin is started. With the tool of the SDK found, ctest runs the plugin as the application
# would. LUARDEX_TOOL names the tool, or OFF to add no tests. Without the SDK's tool and without LUARDEX_TOOL the
# plugin builds, and its one test fails, saying that nothing was checked. Include this file in the top CMakeLists.txt,
# so that ctest finds the tests in the build folder.
include_guard(GLOBAL)
enable_testing() # Here and not in the function, where it would end with the scope of the function.

set(LUARDEX_TOOL "" CACHE STRING "LuardexPluginTool.exe, a target of that name, or OFF. Empty: the one beside the SDK")

function(luardex_add_plugin program)
  cmake_parse_arguments(PARSE_ARGV 1 plugin "" "DIRECTORY;OUTPUT;DESTINATION;SCRIPT;TEST_NAME" "SOURCES;LIBRARIES")
  if(plugin_UNPARSED_ARGUMENTS OR plugin_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR "luardex_add_plugin(${program}): not understood: "
      "${plugin_UNPARSED_ARGUMENTS} ${plugin_KEYWORDS_MISSING_VALUES}")
  endif()
  if(NOT plugin_DIRECTORY)
    set(plugin_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
  endif()
  get_filename_component(folder "${plugin_DIRECTORY}" ABSOLUTE)
  if(NOT plugin_SOURCES)
    set(plugin_SOURCES main.cpp)
  endif()
  if(NOT plugin_OUTPUT)
    set(plugin_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${program}/$<CONFIG>")
  endif()
  if(NOT DEFINED plugin_DESTINATION)
    set(plugin_DESTINATION .)
  endif()
  if(NOT plugin_TEST_NAME)
    set(plugin_TEST_NAME "${program}")
  endif()

  set(manifest "${folder}/plugin.json")
  if(NOT EXISTS "${manifest}")
    message(FATAL_ERROR "luardex_add_plugin(${program}): there is no plugin.json in ${folder}")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
  file(READ "${manifest}" declared)
  string(JSON entry ERROR_VARIABLE trouble GET "${declared}" entry)
  if(trouble)
    message(FATAL_ERROR "luardex_add_plugin(${program}): plugin.json: ${trouble}")
  elseif(NOT entry STREQUAL "${program}.exe")
    message(FATAL_ERROR "luardex_add_plugin(${program}): \"entry\" in plugin.json is \"${entry}\" and has to be \"${program}.exe\"")
  endif()

  set(sources)
  foreach(source IN LISTS plugin_SOURCES)
    get_filename_component(source "${source}" ABSOLUTE BASE_DIR "${folder}")
    list(APPEND sources "${source}")
  endforeach()
  add_executable(${program} ${sources})
  target_compile_features(${program} PRIVATE cxx_std_20)
  target_include_directories(${program} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../cpp")
  # C++/WinRT can embed the absolute build path unless every translation unit opts out.
  target_compile_definitions(${program} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX WINRT_NO_SOURCE_LOCATION)
  target_compile_options(${program} PRIVATE /W4 /permissive- /utf-8 /EHsc)
  target_link_libraries(${program} PRIVATE windowsapp user32 ${plugin_LIBRARIES})
  # The C++ runtime is part of the program, so that a plugin is two files and needs no installer.
  set_target_properties(${program} PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    RUNTIME_OUTPUT_DIRECTORY "${plugin_OUTPUT}")
  # Every build, not only when the program is linked again: an edit to plugin.json alone has to arrive too.
  add_custom_target(${program}Manifest ALL COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${manifest}" "$<TARGET_FILE_DIR:${program}>" VERBATIM)
  add_dependencies(${program}Manifest ${program})
  if(plugin_DESTINATION)
    install(TARGETS ${program} RUNTIME DESTINATION "${plugin_DESTINATION}")
    install(FILES "${manifest}" DESTINATION "${plugin_DESTINATION}")
  endif()

  set(tool "${LUARDEX_TOOL}")
  if(tool STREQUAL "")
    set(tool "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../bin/LuardexPluginTool.exe")
    if(NOT EXISTS "${tool}")
      # Nothing can be checked. The plugin still builds, and ctest says so instead of passing with no tests.
      message(STATUS "${program}: LuardexPluginTool.exe is not beside the SDK, so ctest fails without checking. LUARDEX_TOOL names the tool, or OFF adds no tests.")
      add_test(NAME ${plugin_TEST_NAME} COMMAND ${CMAKE_COMMAND} -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/LuardexNoTool.cmake")
      return()
    endif()
  elseif(NOT tool)
    return()
  elseif(NOT TARGET "${tool}" AND NOT EXISTS "${tool}")
    message(FATAL_ERROR "LUARDEX_TOOL is not there: ${tool}")
  endif()
  add_test(NAME ${plugin_TEST_NAME} COMMAND "${tool}" smoke --plugin-dir "$<TARGET_FILE_DIR:${program}>" --show)
  # The tool holds a plugin to the time limits of the app, so nothing else runs beside it.
  set_tests_properties(${plugin_TEST_NAME} PROPERTIES TIMEOUT 60 RUN_SERIAL TRUE)
  if(plugin_SCRIPT)
    get_filename_component(script "${plugin_SCRIPT}" ABSOLUTE BASE_DIR "${folder}")
    add_test(NAME ${plugin_TEST_NAME}-script COMMAND "${tool}" test --plugin-dir "$<TARGET_FILE_DIR:${program}>"
      --script "${script}" --show)
    set_tests_properties(${plugin_TEST_NAME}-script PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE)
  endif()
endfunction()
