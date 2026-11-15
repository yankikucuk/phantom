# Fails unless a game that is saved halfway and loaded again ends with the
# same state hash as the same game played in one run. It is run by CTest as
# "cmake -D phantom=<program> -D saveFile=<path> -D arguments=<list>
#  -D half=<tick> -D whole=<tick> -P savedRunCheck.cmake" from the folder
# tests/game, where the program finds the test game's data.

# A script run with -P sets its own policies, as the project does.
cmake_minimum_required(VERSION 3.25)

foreach(name IN ITEMS phantom saveFile half whole)
    if(NOT DEFINED ${name})
        message(FATAL_ERROR "savedRunCheck: pass -D ${name}=<value>")
    endif()
endforeach()

# Runs the program headless with the given arguments and returns the hash line it printed.
function(runHeadless result)
    execute_process(COMMAND "${phantom}" --headless ${ARGN}
        OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "savedRunCheck: phantom ${ARGN} failed:\n${output}${errors}")
    endif()
    string(REGEX MATCH "tick [0-9]+ hash 0x[0-9a-f]+" line "${output}")
    set(${result} "${line}" PARENT_SCOPE)
endfunction()

runHeadless(oneRun ${arguments} --ticks ${whole})
runHeadless(firstHalf ${arguments} --ticks ${half} --save "${saveFile}")
runHeadless(secondHalf --load "${saveFile}" --ticks ${whole})
if(oneRun STREQUAL "" OR NOT oneRun STREQUAL secondHalf)
    message(FATAL_ERROR "savedRunCheck: one run ended with \"${oneRun}\", "
                        "the loaded run with \"${secondHalf}\"")
endif()
message(STATUS "savedRunCheck: both runs ended with ${oneRun}")
