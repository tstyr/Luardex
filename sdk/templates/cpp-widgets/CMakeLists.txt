cmake_minimum_required(VERSION 3.21)
project(LuardexWidgetPlugin LANGUAGES CXX)

set(LUARDEX_SDK "" CACHE PATH "Path to the Luardex SDK directory containing cpp/ and cmake/")
if(NOT EXISTS "${LUARDEX_SDK}/cmake/LuardexPlugin.cmake")
  message(FATAL_ERROR "Set LUARDEX_SDK to an extracted Luardex SDK, 0.10.0-preview.1 or later.")
endif()
include("${LUARDEX_SDK}/cmake/LuardexPlugin.cmake")

# The program has the name that "entry" in plugin.json gives. ctest runs it, and then test.json against it.
luardex_add_plugin(LuardexWidgetPlugin SCRIPT test.json)
