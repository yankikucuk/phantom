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

The first two milestones are in place. The skeleton brought the build
system, the vendored libraries and the core library. The first playable
slice added the Lua script host, game definitions and maps written in
Lua, the entity component system with route finding, local avoidance and
combat, commands, replays, the front camera view and the interface for
selecting units and giving orders. Units are drawn as simple
placeholder shapes until the sprite pipeline exists. The planned order of
work is described in `docs/roadmap.md`.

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
mode of Lua and the sandbox of the script host, the loading of the test
game's definitions and map, route finding, commands and their checks,
and combat. The determinism test plays a scripted game twice with the
same seed and requires the same state hash on every tick, and the replay
test records that game and plays it back to identical hashes. The crowd
test sends two armies of 250 units into each other and prints the tick
time. The test `floatCheck` fails if any file in `src/simulation`
contains floating point. Some tests read the test game, so CTest runs the
program from the repository root.

## Playing the slice

Run the program from the repository root, because it finds the test game
in `games/proving`:

```sh
build/default/src/phantom
```

This opens a window titled "Phantom" with the map called the crossing.
You command the blue side on the left, and the red side on the right
waits for you. A ridge of grey rock runs through the middle of the map,
with dark cliffs inside it. Riflemen, the small discs, can climb over the
rock, while scouts, the vehicles with a white wedge at the front, have
to drive through the open pass in the middle. Nothing crosses a cliff.
Each side also has an outpost, a building that fires at enemies in range.

The simulation runs at the tick rate of the game, and the window is
drawn at the refresh rate of the display, between the last two ticks.

### Controls

| Input | Action |
|---|---|
| Left click on a blue unit | Selects that unit |
| Left drag | Selects every blue unit inside the box, or the buildings when the box holds no unit |
| Shift with a click or a drag | Adds to the selection |
| Right click on the ground | Moves the selection there, shown by a green marker |
| Right click on a red unit | Attacks it, shown by a red marker |
| Arrow keys, or the mouse at the window's edge | Scroll the view |

Selected units show a white frame and a health bar, and damaged units
always show their health bar. A yellow line marks every shot.

### Options

| Option | Meaning |
|---|---|
| `--headless` | Runs the game without a window and prints the final state hash |
| `--ticks count` | Stops after this many ticks; a headless run without a replay defaults to 600 |
| `--seed number` | Sets the seed of the simulation's random numbers, which defaults to 1 |
| `--game folder` | Loads the game from this folder, which defaults to `games/proving` |
| `--map name` | Plays the map in the game's `maps` folder with this name, which defaults to `crossing` |
| `--record file.phr` | Records the game into a replay file |
| `--replay file.phr` | Plays a replay back and checks its stored state hashes |

For example, `phantom --headless --ticks 600` prints a line such as
`tick 600 hash 0x...`, and the same options always print the same hash.
A game recorded with `phantom --record game.phr` can be watched again
with `phantom --replay game.phr`. A playback prints whether every stored
hash matched, and `phantom --headless --replay game.phr` does the same
without a window and fails when the replay was not reproduced.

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
15. [Decisions of the first playable slice](docs/decisions/firstPlayableSlice.md)
16. [Shaders](docs/decisions/shaders.md)

## Layout

| Path | Purpose |
|---|---|
| `src/main.c` | The entry point, which reads the settings and runs the main loop or the headless mode |
| `src/platform` | The window, input, timing and the GPU device; the only code that uses SDL |
| `src/core` | Memory arenas and pools, handles, fixed-point math, angles, random numbers and the state hash |
| `src/script` | The Lua host and its sandbox; the only code that uses the Lua interface |
| `src/data` | The loaders of game definitions and maps |
| `src/simulation` | The deterministic game simulation with its entities, systems and commands, which uses no floating point |
| `src/replay` | Writing and reading replay files |
| `src/match` | A running game, which ties the definitions, the map, the world and the replays together |
| `src/render` | The camera, the drawing canvas and the renderer, which draws the simulation's snapshots |
| `src/interface` | The local player's selection, camera scrolling and orders |
| `games/proving` | The test game: its definitions in Lua and its map |
| `vendor` | The pinned sources of SDL3 and Lua, described in `vendor/README.md` |
| `tests` | Unit tests, the determinism, replay and crowd tests, and their fixtures, run through CTest |
| `tools` | Scripts for formatting, static analysis and generating the sine table |
| `cmake` | The vendored-library setup, the Windows toolchain and the floating-point check |
| `docs` | Design decisions and the roadmap |

Later milestones add `src/audio` for mixing and positional sound.
