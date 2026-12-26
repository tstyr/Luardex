# Update, installation and distribution. Kept out of the root file so that it can grow on its own.
# docs/distribution.md describes the parts.
set(update_definitions UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
set(update_options /W4 /permissive- /utf-8 /EHsc)

function(luardex_program target)
  target_compile_features(${target} PRIVATE cxx_std_20)
  target_compile_definitions(${target} PRIVATE ${update_definitions})
  target_compile_options(${target} PRIVATE ${update_options})
  set_property(TARGET ${target} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endfunction()

function(luardex_resource target file_name description)
  configure_file("${CMAKE_SOURCE_DIR}/src/update/program.rc.in" "${CMAKE_BINARY_DIR}/generated/${target}.rc" @ONLY)
  target_sources(${target} PRIVATE "${CMAKE_BINARY_DIR}/generated/${target}.rc")
endfunction()

set(core ${CMAKE_SOURCE_DIR}/src/core)
add_library(LuardexUpdateCore STATIC
  apply.cpp engine.cpp files.cpp http.cpp layout.cpp manifest.cpp package.cpp package_path.cpp policy.cpp
  process_platform.cpp release.cpp semver.cpp signature.cpp state.cpp trust_state.cpp
  ${core}/storage.cpp ${core}/data_profile.cpp)
luardex_program(LuardexUpdateCore)
target_link_libraries(LuardexUpdateCore PUBLIC bcrypt crypt32 winhttp windowsapp shell32 ole32 uuid user32)
luardex_use_precompiled(LuardexUpdateCore)

# Runs only when asked: never resident.
add_executable(LuardexUpdater WIN32 ${CMAKE_SOURCE_DIR}/src/updater/main.cpp
  ${CMAKE_SOURCE_DIR}/src/recovery/recovery.cpp ${CMAKE_SOURCE_DIR}/src/recovery/recovery_journal.cpp)
luardex_program(LuardexUpdater)
luardex_resource(LuardexUpdater LuardexUpdater.exe "Luardex Updater")
target_link_libraries(LuardexUpdater PRIVATE LuardexUpdateCore)

# Installed as <root>\Luardex.exe; starts the current version.
add_executable(LuardexLauncher WIN32 ${CMAKE_SOURCE_DIR}/src/launcher/main.cpp
  files.cpp layout.cpp semver.cpp ${core}/storage.cpp ${core}/data_profile.cpp)
luardex_program(LuardexLauncher)
luardex_resource(LuardexLauncher Luardex.exe "Luardex")
target_link_libraries(LuardexLauncher PRIVATE shell32 ole32 uuid user32)

add_executable(LuardexPackageTool ${CMAKE_SOURCE_DIR}/src/tools/package_tool.cpp)
luardex_program(LuardexPackageTool)
target_link_libraries(LuardexPackageTool PRIVATE LuardexUpdateCore)
luardex_use_precompiled(LuardexPackageTool)

if(BUILD_TESTING)
  set(tests ${CMAKE_SOURCE_DIR}/tests/update)
  set(work ${CMAKE_BINARY_DIR}/Testing/Update)

  add_test(NAME distribution-inventory COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${tests}/Test-DistributionInventory.ps1")
  set_tests_properties(distribution-inventory PROPERTIES TIMEOUT 60)

  add_executable(UpdateProtocolScenario ${tests}/UpdateProtocolScenario.cpp)
  luardex_program(UpdateProtocolScenario)
  target_link_libraries(UpdateProtocolScenario PRIVATE LuardexUpdateCore)
  add_test(NAME update-protocol COMMAND UpdateProtocolScenario "${work}/Protocol/$<CONFIG>")

  # Stands in for the application: it reports healthy, or fails in the ways a new version could.
  add_executable(UpdateTestApp WIN32 ${tests}/UpdateTestApp.cpp)
  luardex_program(UpdateTestApp)
  target_link_libraries(UpdateTestApp PRIVATE LuardexUpdateCore)

  add_executable(UpdateEngineScenario ${tests}/UpdateEngineScenario.cpp)
  luardex_program(UpdateEngineScenario)
  target_link_libraries(UpdateEngineScenario PRIVATE LuardexUpdateCore)
  add_dependencies(UpdateEngineScenario UpdateTestApp LuardexLauncher)
  add_test(NAME update-engine COMMAND UpdateEngineScenario "${work}/Engine/$<CONFIG>"
    $<TARGET_FILE:UpdateTestApp> $<TARGET_FILE:LuardexLauncher>)

  add_executable(UpdateHttpScenario ${tests}/UpdateHttpScenario.cpp)
  luardex_program(UpdateHttpScenario)
  target_link_libraries(UpdateHttpScenario PRIVATE LuardexUpdateCore ws2_32)
  add_test(NAME update-http COMMAND UpdateHttpScenario)

  luardex_use_precompiled(UpdateProtocolScenario UpdateTestApp UpdateEngineScenario UpdateHttpScenario)

  set_tests_properties(update-protocol update-http PROPERTIES TIMEOUT 60)
  # The engine cases start processes and share one instance name.
  set_tests_properties(update-engine PROPERTIES TIMEOUT 300 COST 30)
endif()

add_subdirectory(${CMAKE_SOURCE_DIR}/src/setup ${CMAKE_BINARY_DIR}/src/setup)
