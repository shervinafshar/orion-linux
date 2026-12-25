# Run at build time: cmake -DSOURCE_DIR=... -DVERSION=... -DOUT=... -P build_id.cmake
# Writes a tiny header. The file is only replaced when its content changes,
# so only files that include it rebuild when the commit changes.
find_package(Git QUIET)
set(ID "")
if(GIT_FOUND)
    execute_process(
        COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty
        WORKING_DIRECTORY ${SOURCE_DIR}
        OUTPUT_VARIABLE ID
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
endif()
if(ID STREQUAL "")
    set(ID "${VERSION}+unknown")
endif()
file(WRITE ${OUT}.tmp "#pragma once\n#define APPLICATION_BUILD_ID \"${ID}\"\n")
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OUT}.tmp ${OUT})
file(REMOVE ${OUT}.tmp)
