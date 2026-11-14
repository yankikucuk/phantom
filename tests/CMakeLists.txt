# Every test is a small program that returns a non-zero status when one of
# its checks fails. The tests that load data find the test game and the
# fixtures through the two folders defined here.

function(phantomTest name)
    add_executable(${name} ${name}.c)
    target_link_libraries(${name} PRIVATE ${ARGN} phantomWarnings)
    target_compile_definitions(${name} PRIVATE
        PHANTOM_GAME_FOLDER="${PROJECT_SOURCE_DIR}/games/proving"
        PHANTOM_FIXTURE_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    add_test(NAME ${name} COMMAND ${name})
endfunction()

phantomTest(arenaTest phantomCore)
phantomTest(handleTest phantomCore)
phantomTest(poolTest phantomCore)
phantomTest(fixedPointTest phantomCore)
phantomTest(angleTest phantomCore)
phantomTest(randomTest phantomCore)
phantomTest(stateHashTest phantomCore)
phantomTest(determinismTest phantomSimulation)
phantomTest(luaDeterministicTest lua)
phantomTest(scriptSandboxTest phantomScript)
phantomTest(definitionsTest phantomData)
phantomTest(mapTest phantomData)
phantomTest(routeFindingTest phantomSimulation)

# The angle test compares the sine table with the C library's sin().
if(UNIX)
    target_link_libraries(angleTest PRIVATE m)
endif()

# The simulation must not contain floating point. The second test runs the
# same check on a sample that does, and passes only if the check fails.
add_test(NAME floatCheck
    COMMAND ${CMAKE_COMMAND} -D "folder=${PROJECT_SOURCE_DIR}/src/simulation"
            -P "${PROJECT_SOURCE_DIR}/cmake/floatCheck.cmake")
add_test(NAME floatCheckDetectsFloats
    COMMAND ${CMAKE_COMMAND} -D "folder=${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
            -P "${PROJECT_SOURCE_DIR}/cmake/floatCheck.cmake")
set_tests_properties(floatCheckDetectsFloats PROPERTIES WILL_FAIL TRUE)

# The headless mode must run and print the final state hash.
add_test(NAME headlessRun COMMAND phantom --headless --ticks 600)
set_tests_properties(headlessRun PROPERTIES
    PASS_REGULAR_EXPRESSION "^tick 600 hash 0x[0-9a-f]+")
