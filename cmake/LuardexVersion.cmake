# The one place the version is written. The executables, their version resources and the update
# manifest all follow it. A prerelease ends in a number, which becomes the fourth file version field.
set(written "0.1.0-alpha.8")
# A build folder keeps the version it was made with. One that nobody chose follows this file.
if("$CACHE{LUARDEX_VERSION}" STREQUAL "$CACHE{LUARDEX_VERSION_WRITTEN}")
  unset(LUARDEX_VERSION CACHE)
endif()
set(LUARDEX_VERSION "${written}" CACHE STRING "SemVer of this build")
set(LUARDEX_VERSION_WRITTEN "${written}" CACHE INTERNAL "The version cmake/LuardexVersion.cmake had")
if(NOT LUARDEX_VERSION STREQUAL written)
  message(WARNING "Building ${LUARDEX_VERSION}, chosen for this build folder; cmake/LuardexVersion.cmake says ${written}. "
    "Without a choice of yours, start afresh: Build.ps1 -Fresh")
endif()

if(NOT LUARDEX_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)(-[0-9A-Za-z.-]*)?$")
  message(FATAL_ERROR "LUARDEX_VERSION is not X.Y.Z or X.Y.Z-prerelease: ${LUARDEX_VERSION}")
endif()
set(LUARDEX_VERSION_MAJOR ${CMAKE_MATCH_1})
set(LUARDEX_VERSION_MINOR ${CMAKE_MATCH_2})
set(LUARDEX_VERSION_PATCH ${CMAKE_MATCH_3})
set(prerelease "${CMAKE_MATCH_4}")
# A release without a prerelease sorts above every prerelease of the same X.Y.Z.
set(LUARDEX_VERSION_BUILD 65535)
if(prerelease)
  set(LUARDEX_VERSION_BUILD 0)
  if(prerelease MATCHES "\\.([0-9]+)$")
    set(LUARDEX_VERSION_BUILD ${CMAKE_MATCH_1})
  endif()
endif()
configure_file("${CMAKE_CURRENT_LIST_DIR}/luardex_version.h.in"
  "${CMAKE_BINARY_DIR}/generated/luardex_version.h" @ONLY)
include_directories("${CMAKE_BINARY_DIR}/generated")
