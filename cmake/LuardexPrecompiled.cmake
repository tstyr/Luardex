# One precompiled header for the application, the update code and the tests.
#
# It belongs to a target of its own: REUSE_FROM also makes a target wait for the one that owns the header,
# so when the application owned it, building a single test built the whole application first.
#
# Parsing these headers takes most of the compile time. List only headers from outside the project, so
# editing src/ never rebuilds the precompiled header. Leave out <initguid.h> and headers that define GUIDs.
# Sources still include what they use: configure with -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON to check.
add_library(LuardexPrecompiled OBJECT ${CMAKE_SOURCE_DIR}/cmake/precompiled.cpp)
target_compile_features(LuardexPrecompiled PRIVATE cxx_std_20)
target_compile_definitions(LuardexPrecompiled PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(LuardexPrecompiled PRIVATE /W4 /permissive- /utf-8 /EHsc)
set_property(TARGET LuardexPrecompiled PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_precompile_headers(LuardexPrecompiled PRIVATE
  <windows.h> <windowsx.h> <shellapi.h> <shlobj.h> <shobjidl.h> <shlwapi.h> <commctrl.h> <dwmapi.h> <gdiplus.h>
  <wrl/client.h>
  <algorithm> <array> <chrono> <filesystem> <fstream> <functional> <memory> <mutex> <optional> <string>
  <string_view> <thread> <unordered_map> <vector>
  <winrt/Windows.Foundation.h> <winrt/Windows.Foundation.Collections.h> <winrt/Windows.Data.Json.h>)

# luardex_use_precompiled(<target>...): only for targets built with the definitions and runtime above.
function(luardex_use_precompiled)
  foreach(target IN LISTS ARGN)
    target_compile_options(${target} PRIVATE /permissive- /EHsc)
    target_precompile_headers(${target} REUSE_FROM LuardexPrecompiled)
  endforeach()
endfunction()
