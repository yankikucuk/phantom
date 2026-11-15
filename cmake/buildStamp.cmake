# Writes the header that names the commit the engine is built from, so the
# relay can refuse players of another build. It runs on every build, not
# only when CMake configures, so a build made after new commits names the
# new commit; it rewrites the header only when the commit changed, so
# nothing is compiled again otherwise.
#
#   cmake -D SOURCE_DIR=<repository> -D OUTPUT=<header> -P buildStamp.cmake
cmake_minimum_required(VERSION 3.25)

execute_process(COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY "${SOURCE_DIR}"
    OUTPUT_VARIABLE build OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
    RESULT_VARIABLE result)
if(NOT result EQUAL 0 OR build STREQUAL "")
    set(build "unknown")
endif()

set(content "/* Written by cmake/buildStamp.cmake on every build. */\n#define PHANTOM_BUILD \"${build}\"\n")
if(EXISTS "${OUTPUT}")
    file(READ "${OUTPUT}" existing)
    if(existing STREQUAL content)
        return()
    endif()
endif()
file(WRITE "${OUTPUT}" "${content}")
