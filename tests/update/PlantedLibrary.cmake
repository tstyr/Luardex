# The installer is started from wherever the browser saved it, among files from anyone. A library with the name of
# a system one beside it must not be loaded.
#   cmake -DSETUP=<LuardexSetup.exe> -DLIBRARY=<bcrypt.dll> -DWORK=<scratch folder> -P PlantedLibrary.cmake
file(REMOVE_RECURSE "${WORK}")
file(COPY "${SETUP}" "${LIBRARY}" DESTINATION "${WORK}")
get_filename_component(library "${LIBRARY}" NAME)
# An unknown option ends it with 2 before it looks at or changes anything.
execute_process(COMMAND "${WORK}/LuardexSetup.exe" --not-an-option RESULT_VARIABLE result TIMEOUT 30)
if(NOT result EQUAL 2)
  message(FATAL_ERROR "The installer ended with ${result}, not 2.")
endif()
if(EXISTS "${WORK}/${library}.loaded")
  message(FATAL_ERROR "The installer loaded the ${library} beside it.")
endif()
