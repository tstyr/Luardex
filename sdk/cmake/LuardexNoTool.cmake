# The test that LuardexPlugin.cmake adds where there is no tool: it fails, so that ctest does not pass with nothing
# checked.
message(FATAL_ERROR "Nothing was checked: LuardexPluginTool.exe is not beside the SDK. Configure again with "
  "-DLUARDEX_TOOL=<path to LuardexPluginTool.exe>, or with -DLUARDEX_TOOL=OFF to add no tests.")
