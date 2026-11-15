#!/bin/sh
# Prints the quarter-wave sine table that src/engine/core/angle.c contains.
#
# Entry i holds sin(i / 1024 * pi / 2) in Q16.16, rounded to the nearest
# value. The table is generated once and stored in the source, because
# the C library's sin() may round differently on different machines,
# while the simulation needs the same numbers everywhere. The unit test
# tests/angleTest.c checks the stored table against sin().
set -eu

awk 'BEGIN {
    pi = atan2(0, -1)
    for (i = 0; i <= 1024; i++) {
        value = int(sin(i / 1024 * pi / 2) * 65536 + 0.5)
        separator = (i % 8 == 7 || i == 1024) ? ",\n" : ", "
        printf "%s%d%s", (i % 8 == 0 ? "    " : ""), value, separator
    }
}'
