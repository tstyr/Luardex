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
# main.cpp says the same for those loaded later.
luardex_system_libraries_only(LuardexSetup)

if(BUILD_TESTING)
  add_executable(SetupScenario ${CMAKE_SOURCE_DIR}/tests/update/SetupScenario.cpp setup.cpp
    ${CMAKE_SOURCE_DIR}/src/services/startup_entry.cpp)
  luardex_program(SetupScenario)
  target_link_libraries(SetupScenario PRIVATE LuardexUpdateCore advapi32)
  luardex_use_precompiled(SetupScenario)
  add_dependencies(SetupScenario UpdateTestApp LuardexLauncher)
  add_test(NAME setup-install COMMAND SetupScenario "${CMAKE_BINARY_DIR}/Testing/Update/Setup/$<CONFIG>"
    $<TARGET_FILE:UpdateTestApp> $<TARGET_FILE:LuardexLauncher>)
  set_tests_properties(setup-install PROPERTIES TIMEOUT 120)

  add_library(PlantedLibrary SHARED ${CMAKE_SOURCE_DIR}/tests/update/PlantedLibrary.cpp)
  luardex_program(PlantedLibrary)
  set_target_properties(PlantedLibrary PROPERTIES OUTPUT_NAME bcrypt
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Testing/PlantedLibrary/$<CONFIG>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/Testing/PlantedLibrary/$<CONFIG>")
  add_dependencies(PlantedLibrary LuardexSetup)
  if(NOT LUARDEX_SANITIZE) # luardex_system_libraries_only does nothing there.
    add_test(NAME setup-planted-library COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:LuardexSetup>
      -DARGUMENTS=--not-an-option -DLIBRARY=$<TARGET_FILE:PlantedLibrary>
      -DWORK=${CMAKE_BINARY_DIR}/Testing/Update/Planted/$<CONFIG>
      -P ${CMAKE_SOURCE_DIR}/tests/update/PlantedLibrary.cmake)
    add_test(NAME app-planted-library COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:DesktopExtension>
      "-DARGUMENTS=--dev-profile;--open;no-such-page" -DLIBRARY=$<TARGET_FILE:PlantedLibrary>
      -DWORK=${CMAKE_BINARY_DIR}/Testing/Update/PlantedApp/$<CONFIG>
      -P ${CMAKE_SOURCE_DIR}/tests/update/PlantedLibrary.cmake)
    set_tests_properties(setup-planted-library app-planted-library PROPERTIES TIMEOUT 60)
  endif()
endif()
