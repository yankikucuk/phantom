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

The project is in its design stage and contains no code yet. The design
decisions are written up in the `docs/decisions` folder, and the planned
order of work is described in `docs/roadmap.md`.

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

## Planned layout

The repository will be organised as follows once code is added.

| Folder | Purpose |
|---|---|
| `src/platform` | The window, input, the audio device and timing, built on SDL3 |
| `src/core` | Memory arenas and pools, containers, fixed-point math and handles |
| `src/simulation` | The deterministic game simulation, which uses no floating point |
| `src/render` | Renderers and cameras, starting with the sprite renderer |
| `src/audio` | Mixing and positional sound |
| `src/script` | The Lua host and the sandbox for mods |
| `src/data` | Loading game definitions and assets |
| `vendor` | The pinned source code of SDL3 and Lua |
| `tests` | Unit tests and determinism tests, run through CTest |
| `tools` | Scripts for formatting, packaging and cross-compiling |
| `docs` | Design decisions and the roadmap |
