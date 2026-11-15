# Installs the kit and builds the project template against it, as an
# outside game would be built, then plays the template's game headless and
# runs the template's own tests. It is run by CTest as
#
#   cmake -D build=<engine build> -D output=<folder> -D template=<template>
#         -D generator=<generator> -D compiler=<C compiler> -D flags=<C flags>
#         -D linkerFlags=<linker flags> -P kitCheck.cmake

foreach(variable build output template generator compiler)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "kitCheck: pass -D ${variable}=...")
    endif()
endforeach()

set(kit "${output}/kit")
set(gameBuild "${output}/templateBuild")
file(REMOVE_RECURSE "${kit}" "${gameBuild}")

function(run what)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "kitCheck: ${what} failed:\n${out}\n${err}")
    endif()
    set(lastOutput "${out}" PARENT_SCOPE)
endfunction()

run("installing the kit" "${CMAKE_COMMAND}" --install "${build}" --prefix "${kit}")
run("configuring the template" "${CMAKE_COMMAND}" -S "${template}" -B "${gameBuild}"
    -G "${generator}" "-DCMAKE_C_COMPILER=${compiler}" "-DCMAKE_C_FLAGS=${flags}"
    "-DCMAKE_EXE_LINKER_FLAGS=${linkerFlags}" "-DCMAKE_PREFIX_PATH=${kit}")
run("building the template" "${CMAKE_COMMAND}" --build "${gameBuild}")
execute_process(COMMAND "${gameBuild}/myGame" --headless --ticks 120
    WORKING_DIRECTORY "${template}" RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0 OR NOT out MATCHES "tick 120 hash 0x[0-9a-f]+")
    message(FATAL_ERROR "kitCheck: the template's game did not play:\n${out}\n${err}")
endif()
run("testing the template" "${CMAKE_CTEST_COMMAND}" --test-dir "${gameBuild}"
    --output-on-failure)
message(STATUS "kitCheck: the template builds against the installed kit and plays")
