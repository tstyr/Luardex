# LuardexPluginTool validate and the "preview" of a manifest: a good one passes, a wrong one is named (exit 3).
# -DTOOL=<the tool> -DWORK=<a folder this script may replace>
function(check preview expected said)
  file(REMOVE_RECURSE "${WORK}")
  file(WRITE "${WORK}/plugin.exe" "x") # The tool looks at it and does not run it here.
  file(WRITE "${WORK}/plugin.json" "{\"manifestVersion\":1,\"apiVersion\":0,\"id\":\"test.preview.tool\","
    "\"name\":\"Test\",\"version\":\"1.0.0\",\"entry\":\"plugin.exe\",\"contributes\":[\"topbar\"],"
    "\"preview\":${preview}}")
  execute_process(COMMAND "${TOOL}" validate --plugin-dir "${WORK}" RESULT_VARIABLE result OUTPUT_VARIABLE output)
  if(NOT result STREQUAL "${expected}" OR NOT output MATCHES "${said}")
    message(FATAL_ERROR "validate with the preview ${preview}: exit ${result}, expected ${expected} and '${said}'\n${output}")
  endif()
endfunction()

check("{\"view\":{\"type\":\"text\",\"text\":\"a\"}}" 0 "Manifest, entry path")
check("{\"view\":{\"type\":\"image\",\"source\":\"media.artwork\"}}" 3 "cannot show an image")
check("\"a picture\"" 3 "not an object")
