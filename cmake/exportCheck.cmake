# Fails when the shared library exports a function that is not part of the
# public interface, as docs/decisions/engineSdk.md decides: every exported
# function must carry the prefix phantom. It is run by CTest as
# "cmake -D library=<file> -D nm=<program> -P exportCheck.cmake".

# A script run with -P sets its own policies, as the project does.
cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED library OR NOT DEFINED nm)
    message(FATAL_ERROR "exportCheck: pass -D library=<file> and -D nm=<program>")
endif()

execute_process(COMMAND "${nm}" -g --defined-only "${library}"
    OUTPUT_VARIABLE symbols RESULT_VARIABLE result ERROR_VARIABLE problem)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "exportCheck: ${nm} failed on ${library}: ${problem}")
endif()

string(REPLACE "\n" ";" lines "${symbols}")
set(foreign "")
set(public 0)
foreach(line IN LISTS lines)
    # A line is "address type name"; only functions and data count.
    if(NOT line MATCHES "^[0-9a-fA-F]+ [TDBSR] (.+)$")
        continue()
    endif()
    set(name "${CMAKE_MATCH_1}")
    string(REGEX REPLACE "^_" "" name "${name}")
    if(name MATCHES "^phantom")
        math(EXPR public "${public} + 1")
    else()
        list(APPEND foreign "${name}")
    endif()
endforeach()

if(foreign)
    list(JOIN foreign "\n  " report)
    message(FATAL_ERROR "exportCheck: the library exports names outside the interface:\n  ${report}")
endif()
if(public EQUAL 0)
    message(FATAL_ERROR "exportCheck: the library exports no public function")
endif()
message(STATUS "exportCheck: ${public} public names and nothing else")
