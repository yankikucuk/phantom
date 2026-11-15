# Fails when a source file includes a header of a layer above its own, as
# docs/decisions/engineLayers.md decides. The layers, from the bottom, are
# engine, network, strategy, api (the public interface) and programs, each a folder of the given source
# folder. A file outside every layer fails the check as well. It is run by
# CTest as "cmake -D folder=<src> -P layerCheck.cmake".

# A script run with -P sets its own policies, as the project does.
cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED folder)
    message(FATAL_ERROR "layerCheck: pass the source folder with -D folder=<path>")
endif()

set(layers engine network strategy api programs)

# The public headers, included as "phantom/...", lie outside the layers and
# depend on nothing, so every layer may include them.

# Writes the rank of the layer that a path relative to the source folder
# starts with into the variable, or -1 when it starts with no layer.
function(layerRank path variable)
    string(REGEX MATCH "^[A-Za-z]+" first "${path}")
    list(FIND layers "${first}" rank)
    set(${variable} ${rank} PARENT_SCOPE)
endfunction()

file(GLOB_RECURSE files RELATIVE "${folder}" "${folder}/*.c" "${folder}/*.h")
if(NOT files)
    message(FATAL_ERROR "layerCheck: no C files found in ${folder}")
endif()

set(found "")
foreach(file IN LISTS files)
    layerRank("${file}" ownRank)
    if(ownRank EQUAL -1)
        list(APPEND found "${file} -> (outside every layer)")
        continue()
    endif()
    file(STRINGS "${folder}/${file}" includes REGEX "^#include \"[A-Za-z]+/")
    foreach(line IN LISTS includes)
        string(REGEX REPLACE "^#include \"([^\"]+)\".*$" "\\1" header "${line}")
        layerRank("${header}" headerRank)
        if(headerRank GREATER ownRank)
            list(APPEND found "${file} -> ${header}")
        endif()
    endforeach()
endforeach()

set(report "")
foreach(include IN LISTS found)
    string(APPEND report "  ${include}\n")
endforeach()

if(NOT report STREQUAL "")
    message(FATAL_ERROR "layerCheck: these includes reach a higher layer:\n${report}")
endif()
message(STATUS "layerCheck: no include reaches a higher layer")
