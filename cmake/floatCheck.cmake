# Fails when a C source or header in the given folder could use floating
# point. It is run by CTest as "cmake -D folder=<path> -P floatCheck.cmake".
#
# The check works on the plain text, comments included, which keeps it
# simple and strict. It rejects the words "float" and "double" and every
# number written with a decimal point, an exponent or a float suffix,
# such as 1.5, .5, 2e3, 1f or 0x1p4. Floating point also hides behind
# whole numbers, as in (int)sqrt(16), so it rejects the headers of the
# floating-point functions and types (math.h, tgmath.h, float.h, fenv.h
# and complex.h), the types float_t, double_t, _FloatN and __fp16, and the
# compiler's own functions of them (__builtin_sqrt and its kin).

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
        elseif(word MATCHES "^(float_t|double_t|_Float[0-9]+x?|__fp16|__bf16|_Complex)$")
            list(APPEND problems "${file}: uses the floating-point type '${word}'")
        elseif(word MATCHES
               "^__builtin_(sqrt|cbrt|hypot|pow|exp|log|sin|cos|tan|asin|acos|atan|floor|ceil|round|trunc|fabs|fmod|fma|nan|inf|huge_val)")
            list(APPEND problems "${file}: uses the floating-point function '${word}'")
        endif()
    endforeach()

    # Headers: the floating-point functions and types come from these.
    string(REGEX MATCHALL "#[ \t]*include[ \t]*<(math|tgmath|float|fenv|complex)\\.h>" headers
        "${text}")
    foreach(header IN LISTS headers)
        list(APPEND problems "${file}: includes the floating-point header in '${header}'")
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
