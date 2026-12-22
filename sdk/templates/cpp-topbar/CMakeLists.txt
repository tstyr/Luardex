cmake_minimum_required(VERSION 3.21)
project(LuardexTopbarPlugin LANGUAGES CXX)

set(LUARDEX_SDK "" CACHE PATH "Path to the Luardex SDK directory containing cpp/")
if(NOT EXISTS "${LUARDEX_SDK}/cpp/luardex_plugin.h")
  message(FATAL_ERROR "Set LUARDEX_SDK to an extracted, versioned Luardex SDK.")
endif()

add_executable(LuardexTopbarPlugin main.cpp)
target_compile_features(LuardexTopbarPlugin PRIVATE cxx_std_20)
target_include_directories(LuardexTopbarPlugin PRIVATE "${LUARDEX_SDK}/cpp")
target_compile_definitions(LuardexTopbarPlugin PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(LuardexTopbarPlugin PRIVATE /W4 /permissive- /utf-8 /EHsc)
set_property(TARGET LuardexTopbarPlugin PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(LuardexTopbarPlugin PRIVATE windowsapp)

install(TARGETS LuardexTopbarPlugin RUNTIME DESTINATION .)
install(FILES plugin.json DESTINATION .)
