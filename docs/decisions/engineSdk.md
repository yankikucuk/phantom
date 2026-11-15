# The engine as a kit for making games

## Context

Phantom began as the engine of one game, with that game's content in the
same repository and its missions and computer opponents written in Lua.
The owner decided that Phantom is a game engine product: whoever
downloads it makes their own games with what it offers, in their own
projects and repositories. Games are written in C. Lua is no longer a way
of making a game; it is the way players modify a game that already
exists, and only where the game's maker allows it.

This replaces the roles that `luaScripting.md` gave Lua for missions and
computer opponents, and the line of `engineLayers.md` that kept a game's
content inside this repository. Everything else in those notes stands:
the layers, the deterministic Lua mode, the sandbox and the mod packages.

## Decision

### What is shipped

The engine is shipped as a kit, the same on macOS, Windows and Linux:

| Part | What it is |
|---|---|
| The library `phantom` | The engine, network and strategy layers, built as one shared library. Only the functions of the public interface are exported; every other symbol stays inside the library. |
| The public headers | `include/phantom/`, one header per area and `phantom/phantom.h`, which includes them all. A game includes nothing else of the engine. |
| The tools | `phantomEdit`, `phantomArt` and `phantomPack`, which work on a game's data folder and need none of its code. |
| The CMake package | `find_package(Phantom CONFIG)` gives the target `Phantom::phantom`, the tools as imported programs and the function `phantomAddGame`, which builds a game's program and copies the library beside it. |
| A project template | A small game project that builds and runs as it is, which a maker copies to start. |

A shared library keeps the engine's internal names out of the game's
link, so a game may name its own functions freely. The deterministic
rules do not depend on how the library is linked.

### The public interface

- Public names carry the prefix `phantom` for functions and `Phantom` for
  types and constants (`phantomRun`, `PhantomGame`, `PHANTOM_VERSION`).
  Internal names keep the shorter style of the rest of the code.
- Engine objects are opaque to a game. A game asks for and changes what it
  needs through functions, so the layout of the engine's arrays can change
  without breaking games.
- The interface is versioned by semantic versioning. A game is compiled
  against a major version and states it in its description; the engine
  refuses a game of another major version at start. Minor versions only
  add.
- Fixed-point numbers, angles and the deterministic random numbers are
  part of the public interface, since a game's simulation code needs
  them. Their functions call the engine's own, so a game computes exactly
  what the engine computes.

### A game describes itself and calls the engine

A game's program is small. Its `main` fills a `PhantomGame` and calls
`phantomRun(&game, argc, argv)`, which reads the standard command line
and runs everything else: the window or the headless mode, the lobby,
matches, saves, replays, multiplayer and the main loop. The description
holds:

- the game's name and version, and the folder of its data;
- the missions, the computer opponents, the components and the systems the
  game defines in C;
- the parts of the game that mods may change.

The name and version of the game enter the definitions hash, so two
machines with different builds of a game never play together, since the
hash cannot see the game's code.

### Game logic in C

- **Missions.** A mission is a set of callbacks that react to the events
  the Lua missions knew (start, interval, timer, destroyed, area entered,
  building finished) and act through the same queries and actions. A map
  names its mission in `map.lua` (`mission = "foothold"`).
- **Computer opponents.** An opponent is a callback that thinks at the
  same moments as before and may only give commands.
- **Components and systems.** A game may give entities components of its
  own, which a definition names and fills from its Lua table. A system of
  the game runs in one of a few fixed slots of the tick, such as after the
  commands, after movement, after combat and before dead entities are
  removed, and visits entities in id order.
- **State.** Every piece of game state that the engine keeps for a
  mission, an opponent or a component is a block of plain bytes of a size
  the game states. The engine owns the memory and saves the bytes as they
  are, so the game never writes save code; the blocks of components are
  part of the world and enter its state hash as well. Such a block may
  not hold pointers. All supported machines are little-endian.
- **Hashes of code.** Replays and saved games keep a hash of their
  mission, so they are never continued with another one. The code of a
  mission in C cannot be read, so its hash is made of the game's name and
  version and the mission's name.
- **Determinism.** A game's simulation code follows the engine's rules:
  no floating point, randomness only from the engine's generator, no
  dependence on memory addresses or the clock. The CMake package offers a
  check that scans the folders a game names as its simulation code for
  floating point, like the engine's own check.

### Modding

The description says which parts mods may change: definitions, maps,
missions, computer opponents and behaviours of entities. Nothing is open
unless the game opens it. When modding is closed, the engine refuses
every `.phm` package and loads the game's data only from its own folder
or package. When a part is open, a mod changes it in Lua, in the
deterministic and sandboxed mode `luaScripting.md` describes; the Lua
interfaces for missions, opponents and behaviours mirror the C ones. The
permissions live in the game's code rather than in a data file, so a mod
cannot open what the game keeps closed. Active mods enter the definitions
hash as before.

### Data stays data

Definitions, map metadata, terrain sets, model recipes and the game's
settings stay Lua tables in the game's project. They hold no logic, they
are read once in a sandboxed state while the game loads, and they let a
maker change the balance of a game without building it again.

### The games beside the engine

The proving ground leaves this repository and becomes the first real
game, in a repository of its own that keeps its history and builds
against an installed kit. This repository keeps a small test game in
`tests/game/`, with the content the tests need and a program that uses
only the public interface. Building it in every test run proves that the
public interface is enough to make a game. A further test builds an
outside project against the installed kit.

## Order of the work

1. This note.
2. The public interface's skeleton: the shared library, the export
   macro, hidden internal symbols, and a layer rule that code outside the
   engine may include only `phantom/` headers.
3. `phantomRun` and the game description: the main loop moves from the
   program into the toolkit.
4. Game logic in C: missions, opponents, components and systems, and the
   byte blocks of their state in saves and hashes.
5. The modding permissions.
6. The test game in `tests/game/`.
7. Installing, the CMake package, the outside-project test and the
   project template.
8. The proving ground moves to its own repository, with its mission and
   opponent rewritten in C.
9. The documentation for makers of games.

## How the game's code meets the simulation

- Missions and opponents of a game are found by name before the Lua
  scripts of the same name, so the game's own code always wins.
- A component's table in a definition, such as `heal = { amount = 5 }`,
  gives an entity type the component; its reader turns the table into
  the type's parameters once, while the game loads. The parameters, with
  the components' names and sizes, join the definitions hash only when
  the game has components, so the hashes of other games stay as they
  were.
- The states of components are blocks per entity slot, filled with zeros
  and then by the component's start when an entity appears. They join the
  world's state hash and, from its fifth version, the simulation section
  of saved games.
- The game's systems run at four slots among the toolkit's systems: after
  the commands, after movement and the pushing apart, after the damage,
  and before the dead are removed. A game without systems leaves the
  slots empty, so its worlds tick exactly as before.
- A block of parameters or state is hashed and saved as its bytes, so a
  reader or a system writes its fields into the block directly instead
  of copying a structure whose padding holds whatever lay in memory.

## Modding as it stands

Mod packages (`.phm`, with their manifests and loading order, as
`luaScripting.md` describes) were never built yet, so the permissions
guard what exists: a Lua mission (`mission.lua` beside a map) runs only
when the game opens missions, and a Lua opponent (`opponents/<name>.lua`)
only when it opens opponents. The parts of definitions, maps and
behaviours are kept in the description for the package loader. A match
without the game's code, which only the engine's own tests start, keeps
every part open.

Later the package loader came (decision 58 of the project,
`strategy/data/mods.c`). A mod is a folder whose `mod.lua` names it, its
version, the mods it requires, and everything it brings: definition
files, maps, Lua opponents and Lua behaviours. A `.phm` file is that
folder packed as a zip (`phantomPack mod <folder> <file.phm>`), which the
engine unpacks into the player's folder for the game, under a name made
of the file's hash. Players give mods with `--mod`, in their load order;
a requirement must come earlier. The loader refuses a mod that changes a
part the game keeps closed, a map with a `mission.lua` counting as
missions, and every mod of a game that opens nothing. A mod's definition
files run after the game's in the same loading state, so they change the
game's tables; its maps and opponents are found from the last mod back to
the game, after the game's own C opponents. The mods' names, versions and
the bytes of every file they bring join the definitions hash, so saved
games, replays and multiplayer need the same mods.

Mods bring assets too (decision 59 of the project). Every asset the
engine reads, terrain sets with their textures and decals, `props.lua`,
fonts, sprite sheets, `audio.lua` with its sounds and music, and videos,
is found through one list of content folders (`engine/data/content.c`):
the game's folder first, then the mods in their load order, and a file
comes from the last folder that holds it. A mod thus adds assets and
replaces the game's of the same path, and its files may name the game's,
as a mod's terrain set may paint with the game's rock. The renderer loads
the game's sprite sheet and every mod's sheet of the view, finds a sprite
from the last mod back to the game, and leaves out a mod's sheet packed at
other scales. `phantomArt --mod <folder>` renders and packs only the
sprites whose recipes the mod brings, into the mod's `sprites` folder,
and `phantomEdit --mod <folder>` edits maps in the mod with its terrain
sets and props. A mod lists its asset files and folders in `assets`, which
`phantomPack` packs. Assets change only how the game looks and sounds,
so they stay out of the definitions hash.

The Lua behaviours of mods came with it (`strategy/behaviour/behaviours.c`).
A mod's behaviour files run once in one deterministic, sandboxed Lua
state of the match and declare components with
`behaviour.component(name, { slot, interval, update })`. The match adds
them to the game's own components and systems, so they share the four
slots, after the game's systems of each slot, and the definitions read a
type's table of the name into the type's parameters, as whole numbers,
strings, booleans and tables, written as `stateValue.c` writes them. Each
entity keeps a Lua table as its state, which saved games hold in the
section `BEHV`; the states of entities that are gone are dropped once a
second. The Lua state stays out of the world's hash, but everything the
behaviours do to the world goes through it.

## Where it stands

All nine steps are done. The proving ground lives in a repository of
its own, beside the engine's, whose history
keeps the commits that changed its data, rewritten and signed again; its
mission and computer opponent in C give exactly the state hashes of the
Lua scripts they replaced. `docs/makingGames.md` is the guide for makers
of games.

## Postponed

Nothing of this decision is left over.

## Consequences

- Making a game needs a C compiler and CMake, not only a text editor.
  Balancing a game still needs only its data files.
- The Lua mission and opponent runtimes stay, as the way mods add
  missions and opponents. The test game keeps a Lua mission and a Lua
  opponent in a test mod so that this path stays tested.
- A dedicated server can no longer be one program for every game, since
  each game's logic is its own code; it becomes a mode of each game's
  program, or a second program built from the same game. It became the
  `--server` mode of every game's program (decision 57 of the project).
