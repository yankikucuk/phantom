# Fails when a game's source includes anything of the engine besides the
# public headers, as docs/decisions/engineSdk.md decides: every include in
# quotes must name a header under phantom/, and the system headers in
# angle brackets stay free. It is run by CTest as
# "cmake -D folder=<game sources> -P publicCheck.cmake".

# A script run with -P sets its own policies, as the project does.
cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED folder)
    message(FATAL_ERROR "publicCheck: pass the folder with -D folder=<path>")
endif()

file(GLOB_RECURSE files RELATIVE "${folder}" "${folder}/*.c" "${folder}/*.h")
if(NOT files)
    message(FATAL_ERROR "publicCheck: no C files found in ${folder}")
endif()

set(found "")
foreach(file IN LISTS files)
    file(STRINGS "${folder}/${file}" includes REGEX "^[ \t]*#[ \t]*include[ \t]*\"")
    foreach(line IN LISTS includes)
        string(REGEX REPLACE "^[^\"]*\"([^\"]+)\".*$" "\\1" header "${line}")
        if(NOT header MATCHES "^phantom/")
            list(APPEND found "${file} -> ${header}")
        endif()
    endforeach()
endforeach()

if(found)
    list(JOIN found "\n  " report)
    message(FATAL_ERROR "publicCheck: these includes reach past the public headers:\n  ${report}")
endif()
message(STATUS "publicCheck: only public headers are included")
