# LuardexSetup.exe carries the programs it installs: the application, the updater and the stub launcher.
set(payload ${CMAKE_BINARY_DIR}/setup-payload/$<CONFIG>)
add_custom_command(
  OUTPUT ${payload}/payload.rc
  COMMAND ${CMAKE_COMMAND} -E make_directory ${payload}
  COMMAND LuardexPackageTool payload ${payload}
    "Luardex.exe=$<TARGET_FILE:DesktopExtension>"
    "LuardexUpdater.exe=$<TARGET_FILE:LuardexUpdater>"
    "launcher/Luardex.exe=$<TARGET_FILE:LuardexLauncher>"
  DEPENDS LuardexPackageTool DesktopExtension LuardexUpdater LuardexLauncher
  VERBATIM)

add_executable(LuardexSetup WIN32 main.cpp setup.cpp setup.rc ${payload}/payload.rc ${CMAKE_SOURCE_DIR}/src/resources/app.manifest
  ${CMAKE_SOURCE_DIR}/src/recovery/recovery.cpp ${CMAKE_SOURCE_DIR}/src/recovery/recovery_journal.cpp)
luardex_program(LuardexSetup)
luardex_resource(LuardexSetup LuardexSetup.exe "Luardex Setup")
target_link_libraries(LuardexSetup PRIVATE LuardexUpdateCore advapi32 comctl32)

if(BUILD_TESTING)
  add_executable(SetupScenario ${CMAKE_SOURCE_DIR}/tests/update/SetupScenario.cpp setup.cpp)
  luardex_program(SetupScenario)
  target_link_libraries(SetupScenario PRIVATE LuardexUpdateCore advapi32)
  add_dependencies(SetupScenario UpdateTestApp LuardexLauncher)
  add_test(NAME setup-install COMMAND SetupScenario "${CMAKE_BINARY_DIR}/Testing/Update/Setup/$<CONFIG>"
    $<TARGET_FILE:UpdateTestApp> $<TARGET_FILE:LuardexLauncher>)
  set_tests_properties(setup-install PROPERTIES TIMEOUT 120)
endif()
