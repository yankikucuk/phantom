# Fails when a C source or header in the given folder could use floating
# point. It is run by CTest as "cmake -D folder=<path> -P floatCheck.cmake".
#
# The check works on the plain text, comments included, which keeps it
# simple and strict. It rejects the words "float" and "double" and every
# number written with a decimal point, an exponent or a float suffix,
# such as 1.5, .5, 2e3, 1f or 0x1p4.

# A script run with -P sets its own policies, as the project does.
cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED folder)
    message(FATAL_ERROR "floatCheck: pass the folder to check with -D folder=<path>")
endif()

file(GLOB_RECURSE files "${folder}/*.c" "${folder}/*.h")
if(NOT files)
    message(FATAL_ERROR "floatCheck: no C files found in ${folder}")
endif()

set(problems "")
foreach(file IN LISTS files)
    file(READ "${file}" text)

    # Words: a run of identifier characters that is exactly float or double.
    string(REGEX MATCHALL "[A-Za-z_][A-Za-z0-9_]*" words "${text}")
    foreach(word IN LISTS words)
        if(word STREQUAL "float" OR word STREQUAL "double")
            list(APPEND problems "${file}: uses the keyword '${word}'")
        endif()
    endforeach()

    # Numbers: a run that starts with a digit, or with a dot and a digit.
    # Hexadecimal numbers are floats only with a binary exponent (p).
    string(REGEX MATCHALL "[^A-Za-z0-9_.]\\.?[0-9][A-Za-z0-9_.]*([eEpP][-+][0-9]+)?"
        numbers "${text}")
    foreach(number IN LISTS numbers)
        string(REGEX REPLACE "^[^0-9.]" "" number "${number}")
        if(number MATCHES "^0[xX]")
            if(number MATCHES "[.pP]")
                list(APPEND problems "${file}: contains the floating-point literal '${number}'")
            endif()
        elseif(number MATCHES "[.eE]" OR number MATCHES "[fF]$")
            list(APPEND problems "${file}: contains the floating-point literal '${number}'")
        endif()
    endforeach()
endforeach()

if(problems)
    list(JOIN problems "\n" report)
    message(FATAL_ERROR "floatCheck found floating point in the simulation:\n${report}")
endif()
list(LENGTH files fileCount)
message(STATUS "floatCheck: ${fileCount} files contain no floating point")
