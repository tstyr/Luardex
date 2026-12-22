cmake_minimum_required(VERSION 3.21)
project(LuardexSearchPlugin LANGUAGES CXX)

set(LUARDEX_SDK "" CACHE PATH "Path to the Luardex SDK directory containing cpp/")
if(NOT EXISTS "${LUARDEX_SDK}/cpp/luardex_plugin.h")
  message(FATAL_ERROR "Set LUARDEX_SDK to an extracted, versioned Luardex SDK.")
endif()

add_executable(LuardexSearchPlugin main.cpp)
target_compile_features(LuardexSearchPlugin PRIVATE cxx_std_20)
target_include_directories(LuardexSearchPlugin PRIVATE "${LUARDEX_SDK}/cpp")
target_compile_definitions(LuardexSearchPlugin PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(LuardexSearchPlugin PRIVATE /W4 /permissive- /utf-8 /EHsc)
set_property(TARGET LuardexSearchPlugin PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(LuardexSearchPlugin PRIVATE windowsapp user32)

install(TARGETS LuardexSearchPlugin RUNTIME DESTINATION .)
install(FILES plugin.json DESTINATION .)
