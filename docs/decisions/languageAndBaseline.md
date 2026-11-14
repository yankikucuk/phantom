# Language and technical baseline

## Context

Phantom has to run on macOS, Windows and Linux. It has to move
thousands of units smoothly, and its simulation has to be deterministic,
so that lockstep multiplayer and replays can be added later without
rewriting it. It should also be possible to mod the games built on it
with Lua.

## Decision

Phantom is written in C17. C gives us full control over memory and
performance, and C17 is the newest version of the standard that MSVC,
Clang and GCC all support completely.

The project is built with CMake, using presets for the common
configurations, and its tests run through CTest.

SDL3 provides the window, input, the audio device and access to the
graphics card. Its GPU interface runs on Metal, Vulkan and Direct3D 12,
so a single rendering path serves all three platforms. Lua 5.5 is the
scripting language. Both libraries are copied into the repository at a
pinned version, so every platform builds exactly the same code and no
system packages are needed.

### Determinism

The simulation is a separate library, and it must not contain any
`float` or `double`. The build checks this automatically. All numbers in
the simulation are Q16.16 fixed-point values, and random numbers come
from the engine's own generator rather than from the C library. The
simulation advances at a fixed tick rate, and the renderer interpolates
between the last two ticks so that motion stays smooth at any refresh
rate.

### Memory

Memory is taken from arenas and fixed-size pools, and the simulation
does not allocate memory while a tick is running. Objects refer to each
other through handles, which combine an index with a generation counter,
instead of through pointers. A handle to an object that no longer exists
can therefore be detected, and saving or replaying a game stays simple.

### Layers

The engine is divided into a platform layer, a core library, the
simulation, rendering, audio, scripting and data loading. Anything that
belongs to a single game lives in data files and Lua scripts.

### Quality tooling

All warnings are treated as errors. A separate build configuration runs
the tests with AddressSanitizer and UndefinedBehaviorSanitizer, which
catch memory errors and undefined behaviour. The code is formatted with
clang-format and checked with clang-tidy, and every file reader is fuzz
tested.

## Consequences

Because no compiler enforces memory safety in C, the sanitizer
configuration, the floating-point check and the determinism tests are
part of the test suite from the very first commit. Copying SDL3 and Lua
into the repository makes it larger, but it also makes every build
reproducible.
