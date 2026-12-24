# The installer and the portable program are started from wherever the browser saved them, among files from anyone.
# A library with the name of a system one beside them must not be loaded.
#   cmake -DPROGRAM=<exe> -DARGUMENTS=<list> -DLIBRARY=<bcrypt.dll> -DWORK=<scratch folder> -P PlantedLibrary.cmake
# ARGUMENTS: something unknown, which ends the program with 2 before it looks at or changes anything.
file(REMOVE_RECURSE "${WORK}")
file(COPY "${PROGRAM}" "${LIBRARY}" DESTINATION "${WORK}")
get_filename_component(library "${LIBRARY}" NAME)
get_filename_component(program "${PROGRAM}" NAME)
execute_process(COMMAND "${WORK}/${program}" ${ARGUMENTS} RESULT_VARIABLE result TIMEOUT 30)
if(NOT result EQUAL 2)
  message(FATAL_ERROR "${program} ended with ${result}, not 2.")
endif()
if(EXISTS "${WORK}/${library}.loaded")
  message(FATAL_ERROR "${program} loaded the ${library} beside it.")
endif()
