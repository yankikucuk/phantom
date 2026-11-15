# My Game

A game made with the Phantom engine, started from the engine's project
template. Rename it, then make it your own.

## Building and running

The engine is installed as a kit: a library, its headers in
`include/phantom`, the tools and this template. Point CMake at the kit's
folder and build:

```sh
cmake -S . -B build -D CMAKE_PREFIX_PATH=/path/to/kit
cmake --build build
build/myGame                       # opens the window
build/myGame --headless --ticks 300
```

Run the program from this folder, where it finds its data in `data`.

## What lies where

| Path | What it holds |
|---|---|
| `main.c` | The description of the game, which `phantomRun` takes: its name, version, data folder, first map, and the code of its own |
| `simulation/` | The game's own simulation code: here a component that lets units heal themselves. It must stay free of floating point; the test `myGameDeterminism` checks it |
| `data/game.lua` | The game's settings: title, tick rate, view and the definition files to read |
| `data/definitions.lua` | Terrain classes, movement classes, resources, rules, units and buildings, as Lua tables. Changing them needs no new build |
| `data/maps/` | The maps, each a folder with its `map.lua`; the map editor `phantomEdit` writes them |
| `data/terrain/`, `data/textures/` | The terrain set that paints the ground, and its textures |

Units without sprites are drawn as placeholder shapes. `phantomArt` renders
sprites from Blender models in `data/models`, and fonts named in
`game.lua` let the interface write its texts; the template has neither.

The public headers document everything the engine offers: missions and
computer opponents in C (`phantom/mission.h`, `phantom/opponent.h`), the
game's own components and systems (`phantom/component.h`,
`phantom/world.h`) and the parts that mods may change (`phantom/game.h`).
