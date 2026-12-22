cmake_minimum_required(VERSION 3.21)
project(LuardexPanelPlugin LANGUAGES CXX)

set(LUARDEX_SDK "" CACHE PATH "Path to the Luardex SDK directory containing cpp/")
if(NOT EXISTS "${LUARDEX_SDK}/cpp/luardex_plugin.h")
  message(FATAL_ERROR "Set LUARDEX_SDK to an extracted, versioned Luardex SDK.")
endif()

add_executable(LuardexPanelPlugin main.cpp)
target_compile_features(LuardexPanelPlugin PRIVATE cxx_std_20)
target_include_directories(LuardexPanelPlugin PRIVATE "${LUARDEX_SDK}/cpp")
target_compile_definitions(LuardexPanelPlugin PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(LuardexPanelPlugin PRIVATE /W4 /permissive- /utf-8 /EHsc)
set_property(TARGET LuardexPanelPlugin PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(LuardexPanelPlugin PRIVATE windowsapp)

install(TARGETS LuardexPanelPlugin RUNTIME DESTINATION .)
install(FILES plugin.json DESTINATION .)
