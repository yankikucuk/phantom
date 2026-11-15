# Fails when the committed shader translations do not belong to the
# current shader sources. It is run by CTest as
# "cmake -D folder=<shaders folder> -P shaderCheck.cmake".
#
# tools/compileShaders.sh writes compiled/manifest.txt with the SHA-256 of
# every source and every output. This check recomputes those hashes, so it
# notices a shader that was changed without running the script, an output
# that was edited by hand, and a source or an output that the manifest does
# not list. It needs no shader tools.

# A script run with -P sets its own policies, as the project does.
cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED folder)
    message(FATAL_ERROR "shaderCheck: pass the shaders folder with -D folder=<path>")
endif()

set(manifest "${folder}/compiled/manifest.txt")
if(NOT EXISTS "${manifest}")
    message(FATAL_ERROR "shaderCheck: ${manifest} is missing; run tools/compileShaders.sh")
endif()

# The paths in the manifest are relative to the folder above the shaders folder.
get_filename_component(root "${folder}" DIRECTORY)
file(STRINGS "${manifest}" lines)
set(problems "")
set(listed "")
foreach(line IN LISTS lines)
    if(NOT line MATCHES "^([0-9a-f]+)  (.+)$")
        list(APPEND problems "the manifest line '${line}' is malformed")
        continue()
    endif()
    set(expected "${CMAKE_MATCH_1}")
    set(path "${CMAKE_MATCH_2}")
    list(APPEND listed "${path}")
    if(NOT EXISTS "${root}/${path}")
        list(APPEND problems "${path} is listed but missing")
        continue()
    endif()
    file(SHA256 "${root}/${path}" actual)
    if(NOT actual STREQUAL expected)
        list(APPEND problems "${path} does not match the manifest")
    endif()
endforeach()

# Every source and every output must be listed, so nothing escapes the check.
file(GLOB sources RELATIVE "${root}" "${folder}/*.hlsl")
file(GLOB outputs RELATIVE "${root}"
    "${folder}/compiled/*.spv" "${folder}/compiled/*.msl" "${folder}/compiled/*.dxil")
foreach(path IN LISTS sources outputs)
    if(NOT path IN_LIST listed)
        list(APPEND problems "${path} is not listed in the manifest")
    endif()
endforeach()

if(problems)
    list(JOIN problems "\n" report)
    message(FATAL_ERROR
        "shaderCheck: the translated shaders are out of date; run tools/compileShaders.sh:\n${report}")
endif()
list(LENGTH lines lineCount)
message(STATUS "shaderCheck: ${lineCount} shader files match their manifest")
