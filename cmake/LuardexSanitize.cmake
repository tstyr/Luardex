# AddressSanitizer for the tests: a read after free or out of bounds ends the program at once and names the place.
# For a build folder of its own (Build.ps1 -Sanitize makes work/asan), never for a program that is given to
# anyone: it is slower, takes far more memory and needs a library of the compiler.
option(LUARDEX_SANITIZE "Build everything with AddressSanitizer" OFF)
if(LUARDEX_SANITIZE)
  get_filename_component(LUARDEX_SANITIZE_FOLDER "${CMAKE_CXX_COMPILER}" DIRECTORY)
  if(NOT EXISTS "${LUARDEX_SANITIZE_FOLDER}/clang_rt.asan_dynamic-x86_64.dll")
    message(FATAL_ERROR "Add \"C++ AddressSanitizer\" in the Visual Studio Installer.")
  endif()
  add_compile_options(/fsanitize=address)
  add_link_options(/INCREMENTAL:NO /DEBUG)
  # The line numbers are kept in the objects, so that the shared precompiled header needs no common .pdb.
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded)
  set(CMAKE_MSVC_RUNTIME_CHECKS "") # The /RTC1 of Debug fills the same stack that is watched here.

  # Tests copy programs into other folders and start them there, so the library is found through PATH. Everything
  # is slower, some tests fifty times, so each has four times as long before it counts as hanging.
  function(luardex_sanitize_tests folder)
    get_property(tests DIRECTORY "${folder}" PROPERTY TESTS)
    if(tests)
      set_property(TEST ${tests} DIRECTORY "${folder}" APPEND PROPERTY
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${LUARDEX_SANITIZE_FOLDER}")
    endif()
    foreach(each IN LISTS tests)
      get_property(limit TEST "${each}" DIRECTORY "${folder}" PROPERTY TIMEOUT)
      if(limit)
        math(EXPR limit "${limit} * 4")
        set_property(TEST "${each}" DIRECTORY "${folder}" PROPERTY TIMEOUT "${limit}")
      endif()
    endforeach()
    get_property(inner DIRECTORY "${folder}" PROPERTY SUBDIRECTORIES)
    foreach(each IN LISTS inner)
      luardex_sanitize_tests("${each}")
    endforeach()
  endfunction()
  cmake_language(DEFER CALL luardex_sanitize_tests "${CMAKE_SOURCE_DIR}")
endif()

# luardex_system_libraries_only(<target>): a program started in a download folder loads the libraries it is linked
# to from System32 only, never from beside it. Those that Windows loads later are not affected.
function(luardex_system_libraries_only target)
  if(NOT LUARDEX_SANITIZE) # Its library is not in System32.
    target_link_options(${target} PRIVATE /DEPENDENTLOADFLAG:0x800)
  endif()
endfunction()
