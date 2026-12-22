cmake_minimum_required(VERSION 3.21)
project(LuardexWidgetPlugin LANGUAGES CXX)

set(LUARDEX_SDK "" CACHE PATH "Path to the Luardex SDK directory containing cpp/")
if(NOT EXISTS "${LUARDEX_SDK}/cpp/luardex_plugin.h")
  message(FATAL_ERROR "Set LUARDEX_SDK to an extracted, versioned Luardex SDK.")
endif()

add_executable(LuardexWidgetPlugin main.cpp)
target_compile_features(LuardexWidgetPlugin PRIVATE cxx_std_20)
target_include_directories(LuardexWidgetPlugin PRIVATE "${LUARDEX_SDK}/cpp")
target_compile_definitions(LuardexWidgetPlugin PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(LuardexWidgetPlugin PRIVATE /W4 /permissive- /utf-8 /EHsc)
set_property(TARGET LuardexWidgetPlugin PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(LuardexWidgetPlugin PRIVATE windowsapp)

install(TARGETS LuardexWidgetPlugin RUNTIME DESTINATION .)
install(FILES plugin.json DESTINATION .)
