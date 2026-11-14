# Every test is a small program that returns a non-zero status when one of
# its checks fails.

function(phantomTest name)
    add_executable(${name} ${name}.c)
    target_link_libraries(${name} PRIVATE ${ARGN} phantomWarnings)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

phantomTest(arenaTest phantomCore)
phantomTest(handleTest phantomCore)
phantomTest(poolTest phantomCore)
phantomTest(fixedPointTest phantomCore)
phantomTest(angleTest phantomCore)
phantomTest(randomTest phantomCore)
phantomTest(stateHashTest phantomCore)
phantomTest(luaDeterministicTest lua)

# The angle test compares the sine table with the C library's sin().
if(UNIX)
    target_link_libraries(angleTest PRIVATE m)
endif()
