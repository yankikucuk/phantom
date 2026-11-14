# Phantom

Phantom is a real-time strategy game engine written in C. It runs on
macOS, Windows and Linux.

The first game built on Phantom is a classic base-building strategy game
in which players gather resources, build a base and command armies. The
engine is not tied to that game. Everything that belongs to a particular
game, such as its units, rules, maps and missions, lives in data files
and Lua scripts. The engine itself contains only general-purpose code,
so other strategy games can be built on it as well.

The first games draw two-dimensional sprites that are rendered from
three-dimensional models. The engine is designed so that games with a
real-time three-dimensional view can be built later without rewriting
the simulation, the game data or any mods.

## Project status

The first milestone, the skeleton, is in place. It contains the build
system, the vendored libraries, the core library, a minimal
deterministic simulation and a window in which one marker moves. There
is no gameplay yet. The planned order of work is described in
`docs/roadmap.md`.

## Requirements

- CMake 3.25 or newer and Ninja.
- A C17 compiler: Apple Clang on macOS, or Clang or GCC on Linux.
- For formatting and static analysis, clang-format and clang-tidy from
  Homebrew's LLVM (`brew install llvm`).
- For the Windows build, Homebrew's LLVM and MinGW-w64
  (`brew install llvm mingw-w64`).

SDL3 and Lua are part of the repository, so no other libraries need to
be installed.

## Building and testing

The build is driven by the presets in `CMakePresets.json`. Each preset
builds into its own folder under `build/`.

| Preset | Purpose |
|---|---|
| `default` | An optimised build with debug information |
| `debug` | An unoptimised build for the debugger |
| `sanitize` | A debug build with AddressSanitizer and UndefinedBehaviorSanitizer |
| `windowsCross` | A Windows x64 build, cross-compiled on a Mac with Clang and MinGW-w64 |

```sh
cmake --preset default
cmake --build --preset default
ctest --preset default
```

The same three commands work with `debug` and `sanitize`. The Windows
preset only configures and builds, because its programs run on Windows:

```sh
cmake --preset windowsCross
cmake --build --preset windowsCross
```

The engine is then `build/windowsCross/src/phantom.exe`, and the tests
are in `build/windowsCross/tests/`. Each test is a program that exits
with status 0 when it passes.

The tests cover every module of the core library, the deterministic
mode of Lua, and the determinism of the simulation, which is run twice
with the same seed and the same commands and must produce the same
state hash on every tick. The test `floatCheck` fails if any file in
`src/simulation` contains floating point.

## Running

```sh
build/default/src/phantom
```

This opens a window titled "Phantom" in which a marker wanders across
the ground. The simulation runs at a fixed tick rate, and the window is
drawn at the refresh rate of the display, between the last two ticks.

The program accepts these options:

| Option | Meaning |
|---|---|
| `--headless` | Runs the simulation without a window and prints the final state hash |
| `--ticks count` | Stops after this many ticks; a headless run defaults to 600 |
| `--tick-rate ticks-per-second` | Sets the tick rate, which defaults to 30 |
| `--seed number` | Sets the seed of the simulation's random numbers, which defaults to 1 |

For example, `phantom --headless --ticks 600` prints a line such as
`tick 600 hash 0xefee43c34e84b753`, and the same options always print
the same hash.

## Formatting and static analysis

```sh
tools/format.sh          # formats src/ and tests/ in place
tools/format.sh --check  # only reports files that need formatting
tools/tidy.sh debug      # runs clang-tidy, using the configured debug preset
```

The rules are in `.clang-format` and `.clang-tidy`. Neither tool touches
the vendored libraries.

## Design decisions

The decisions below are listed in the order in which they were made.

1. [Language and technical baseline](docs/decisions/languageAndBaseline.md)
2. [Designing for three dimensions](docs/decisions/designForThreeDimensions.md)
3. [Game definitions in Lua](docs/decisions/gameDefinitions.md)
4. [Simulation tick rate](docs/decisions/tickRate.md)
5. [Entity model](docs/decisions/entityModel.md)
6. [Route finding](docs/decisions/routeFinding.md)
7. [Mission, campaign, saved game, replay and mod files](docs/decisions/fileFormats.md)
8. [Cinematic video](docs/decisions/cinematicVideo.md)
9. [Audio](docs/decisions/audio.md)
10. [Terrain and the map format](docs/decisions/terrain.md)
11. [Sprites rendered from 3D models, and the two camera views](docs/decisions/spritesAndViews.md)
12. [Lua scripting for missions, mods and the computer opponent](docs/decisions/luaScripting.md)
13. [Input and commands](docs/decisions/inputAndCommands.md)
14. [Core foundations of the first milestone](docs/decisions/coreFoundations.md)

## Layout

| Path | Purpose |
|---|---|
| `src/main.c` | The entry point, which reads the settings and runs the main loop or the headless mode |
| `src/platform` | The window, input, timing and the GPU device; the only code that uses SDL |
| `src/core` | Memory arenas and pools, handles, fixed-point math, angles, random numbers and the state hash |
| `src/simulation` | The deterministic game simulation, which uses no floating point |
| `src/render` | The renderer, which draws the simulation's snapshots |
| `vendor` | The pinned sources of SDL3 and Lua, described in `vendor/README.md` |
| `tests` | Unit tests and the determinism test, run through CTest |
| `tools` | Scripts for formatting, static analysis and generating the sine table |
| `cmake` | The vendored-library setup, the Windows toolchain and the floating-point check |
| `docs` | Design decisions and the roadmap |

Later milestones add `src/audio` for mixing and positional sound,
`src/script` for the Lua host and the sandbox for mods, and `src/data`
for loading game definitions and assets.
