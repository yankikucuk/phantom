# Core foundations of the first milestone

## Context

The first milestone builds the foundations that every later part of the
engine relies on: the core library, the simulation's number types, the
state hash, the check that keeps floating point out of the simulation,
and the deterministic mode of Lua. Several of these pieces required a
choice between reasonable options. This document records those choices
and the reasons behind them.

## Decision

### State hash

The state hash is 64-bit FNV-1a, which the engine implements itself in
`src/engine/core/stateHash.c`. FNV-1a is a well-known hash with published test
vectors, it takes only a few lines of code, and it needs no tables. Its
speed is sufficient, because the simulation hashes only a few numbers per
entity. If hashing ever becomes a measurable cost, xxHash64 can replace
it without changing any caller.

The simulation feeds its state into the hash field by field, never as
raw structures, because structures can contain padding bytes whose
contents are undefined. Numbers are always fed in little-endian byte
order, so the hash is the same on every machine.

### Fixed-point numbers and their overflow policy

Simulation numbers are Q16.16 values in a signed 32-bit integer, with
16 bits of fraction. This gives a range of about 32768 world units in
each direction, in steps of 1/65536.

Multiplication and division compute their intermediate results in 64
bits, so they never overflow in the middle of a calculation. When the
final result does not fit into 32 bits, it saturates to the largest or
smallest value instead of wrapping around, because a wrapped value
would, for example, turn a large distance into a negative one. Division
by zero saturates in the direction of the dividend, and zero divided by
zero gives zero, so the simulation never stops on a bad input. Both
operations round toward zero, which is how C defines integer division,
so every compiler gives the same results.

Addition and subtraction use the plain `+` and `-` operators, because
wrapping them in functions would make every formula hard to read. The
simulation keeps its values in range by design, for example by clamping
positions to the world. Signed overflow is undefined behaviour in C, so
the sanitize preset reports any overflow in these operators as an
error.

The square root is computed with the digit-by-digit method on a 64-bit
integer. The root of a sum of squared Q16.16 values is itself a Q16.16
value, so distances are measured without overflow and without floating
point.

### Angle resolution

An angle is an unsigned 16-bit integer with 65536 steps per full turn.
Adding and subtracting angles then wraps around the full turn by itself,
and the resolution of about 0.0055 degrees is far finer than any unit
needs.

Sine and cosine come from a table of the first quarter turn with 1025
entries, between which the engine interpolates linearly. A table for all
65536 angles would take 256 KB, while the quarter table takes 4 KB and
still stays within two steps of Q16.16 of the exact value for every
angle, which `tests/angleTest.c` verifies. The table is generated once
by `tools/sineTable.sh` and stored in the source, because the C
library's `sin` may round differently on different machines.

### Random numbers

The engine's random number generator is PCG32. It is small, fast and
statistically strong, its whole state is two 64-bit numbers that can be
saved with the game, and its reference implementation publishes output
that the unit test compares against. Numbers below a bound are drawn
with rejection sampling, so every value is equally likely.

### Handles and pools

A handle is 32 bits wide: 20 bits for the index and 12 bits for the
generation. This allows about one million objects per pool, and a slot
has to be reused 4095 times before an old handle could match it again.
Generation zero is never used, so the handle with the value zero always
means "no object". A pool takes all of its memory from an arena when it
is created, so the simulation never allocates while a tick runs.

### The floating-point check

The test `floatCheck` runs `cmake/floatCheck.cmake` over every source
and header in `src/simulation`. The script reads the plain text and
fails when it finds the word `float` or `double`, or a number written
with a decimal point, an exponent or a float suffix. Comments are
checked too. This is stricter than necessary, but it keeps the script
short and makes it impossible to hide floating point behind a comment
marker. A second test, `floatCheckDetectsFloats`, runs the same script
on a sample file that contains floating point and passes only if the
script fails, which proves that the check works. (Since the engine's
layers were split, the check covers `src/strategy/simulation`. The tenth
milestone also made it refuse the headers and types of floating point and
the compiler's floating-point functions, which can hide floating point
behind whole numbers, as in `(int)sqrt(v)`; a third test,
`floatCheckDetectsMathFunctions`, proves that part.)

The check is a CMake script rather than a shell script, so that it runs
wherever CMake runs, including on Windows.

### Deterministic mode for Lua

The deterministic mode is a patch to the vendored Lua sources, switched
by one flag per Lua state. While the flag is on, every place where Lua
would create a floating-point number raises an error instead: float
literals, the `/` and `^` operators, arithmetic on existing floats,
library functions that return floats, and the conversion of strings to
floats. Integer arithmetic and the integer division `//` keep working.
Raising an error is safer than silently converting to integers, because
a script that relies on floats fails loudly the first time it runs
rather than desynchronising a multiplayer game later. The patch, the
places it touches and the rules for the host are described in
`vendor/README.md`.

### Simulation, snapshots and the main loop

After every tick, the simulation writes a snapshot that lists the
position of every entity. The renderer reads the previous and the
current snapshot and interpolates between them with floats, so data
flows from the simulation to the renderer only. The main loop pays for
ticks out of an accumulator of elapsed time and catches up by at most
eight ticks per frame, so that a long stall, such as dragging the
window, cannot make the game fall further and further behind.

The platform layer draws rectangles without shaders. It writes the
colour of each rectangle into one texel of a small texture and blits
that texel onto the rectangle, because clearing and blitting are
built into SDL_GPU. Real shaders arrive with the sprite renderer.

## Consequences

The simulation can be tested for determinism from its first version,
and replays and lockstep multiplayer can rely on the state hash later.
Values outside the Q16.16 range saturate rather than crash, which hides
some mistakes, so the tests check the boundaries explicitly. The Lua
patch has to be applied again whenever Lua is updated, which the marked
changes and the list in `vendor/README.md` make straightforward.
