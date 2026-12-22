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

set(core ${CMAKE_SOURCE_DIR}/src/core)
add_library(LuardexUpdateCore STATIC
  files.cpp manifest.cpp package_path.cpp policy.cpp semver.cpp signature.cpp trust_state.cpp
  ${core}/storage.cpp ${core}/data_profile.cpp)
luardex_program(LuardexUpdateCore)
target_link_libraries(LuardexUpdateCore PUBLIC bcrypt crypt32 windowsapp shell32 ole32 uuid user32)

if(BUILD_TESTING)
  set(tests ${CMAKE_SOURCE_DIR}/tests/update)
  set(work ${CMAKE_BINARY_DIR}/Testing/Update)

  add_executable(UpdateProtocolScenario ${tests}/UpdateProtocolScenario.cpp)
  luardex_program(UpdateProtocolScenario)
  target_link_libraries(UpdateProtocolScenario PRIVATE LuardexUpdateCore)
  add_test(NAME update-protocol COMMAND UpdateProtocolScenario "${work}/Protocol/$<CONFIG>")
  set_tests_properties(update-protocol PROPERTIES TIMEOUT 60)
endif()
