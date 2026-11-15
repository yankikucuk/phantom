# Making a game with Phantom

Phantom is shipped as a kit. A game is a project of its own: a small C
program that describes the game to the engine, the game's own code, and a
folder of data. This guide walks through it; `engineSdk.md` explains the
decisions behind it, and the headers in `include/phantom` document every
function; `docs/reference/c.md` and `docs/reference/lua.md` gather them.

## 1. Install the kit

Build the engine and install it into a folder of your choice:

```sh
cmake --preset default
cmake --build --preset default
cmake --install build/default --prefix ~/Developer/sdk/phantom
```

| Installed | What it is |
|---|---|
| `lib/libphantom.*` | The engine as one shared library; on Windows `bin/libphantom.dll` and `lib/libphantom.dll.a` |
| `include/phantom/` | The public headers, the only ones a game includes |
| `bin/phantomEdit`, `bin/phantomArt`, `bin/phantomPack` | The map editor, the sprite renderer and packer, and the packaging tool of sounds, sprite pages and mods |
| `lib/cmake/Phantom/` | The CMake package |
| `share/phantom/template/` | The project template |
| `share/phantom/blender/` | The Blender scripts that `phantomArt` runs |

## 2. Start from the template

Copy `share/phantom/template` into a new folder. It builds and runs as it
is:

```sh
cmake -S . -B build -G Ninja -D CMAKE_PREFIX_PATH=~/Developer/sdk/phantom
cmake --build build
build/myGame
```

`find_package(Phantom)` gives the target `Phantom::phantom` and two
functions: `phantomAddGame(target sources...)` builds the game's program
(and on Windows copies the library beside it), and
`phantomCheckDeterminism(name folder)` adds a test that fails when the
folder holds floating point.

## 3. Describe the game

The program's `main` fills a `PhantomGame` (`phantom/game.h`) and calls
`phantomRun`. The engine then reads the standard command line and runs
the window or the headless mode, the lobby, matches, saves, replays and
multiplayer. The description names:

- the game's name and version, which enter the hashes of saved games,
  replays and multiplayer, so different builds never play together;
- the data folder and the first map;
- the game's missions, computer opponents, components and systems in C;
- the parts that mods may change (`modding`); nothing is open unless the
  game opens it.

The same program is the game's dedicated server when it is started with
`--server <port> --map <name>`: it runs the lobby and the relay of one
multiplayer game without a window or a player of its own.

## 4. Write the data

The data folder holds Lua tables, read once while the game loads. They
hold no logic, so balancing a game needs no new build.

- `game.lua`: the title, the tick rate, the view, the fonts, the list
  of definition files and, optionally, `intro`: the name of a video of
  `videos/` that plays once before the menus at every start (Escape
  skips it, `--no-intro` leaves it out). Each font role (`text`, `heading`) names a `file`,
  a `size`, an optional `smallest` size and optional `fallbacks`: up to
  four further font files that supply the letters its own font lacks,
  tried in their order. Text in Arabic, Hebrew or any script beyond
  Latin is shaped and written from right to left where the script asks
  for it, so a game reaches such languages by naming fonts that cover
  them.
- Definitions: terrain classes, movement classes, resources, rules, and
  the units and buildings with the toolkit's components (movement,
  weapon, turret, health, sight, building, harvester, refinery, factory,
  power, and `minimapProvider`, which makes the minimap depend on owning
  such a building) and the game's own. A building that says
  `powerFollowsHealth = true` makes only the share of its power that its
  health is of its maximum, so damaged plants give less.
- `maps/<name>/map.lua`: the map; `phantomEdit` edits maps and writes
  them as `.phx` packages. A map that names `mission = "name"` is played
  as that mission. A map has at most 512 cells along each edge, and any
  of its cells may hold resources.
- `audio.lua`: the sounds of the entity types and of the game, the
  pieces of music by name and, optionally, `battleMusic`, which makes
  the music follow the battle around the player. Its `levels` go from
  the calmest to the fiercest, each with the `music` it plays in turn;
  every level after the first starts when the battle's measure reaches
  its `enter` and gives way to a calmer one when the measure has stayed
  below its `leave` (half of `enter` unless given) for `linger` seconds
  (15). The measure adds `attacked` points (2) for each of the player's
  units and buildings that loses health on a tick and `combat` points
  (1) for each shot, landing and death heard within `near` cells (12) of
  the player's forces, and halves every `halfLife` seconds (8). A
  mission that chooses its music with `playMusic` takes precedence. The
  masters may be at any rate; sounds are resampled to 48 kHz while they
  load, music must be at 48 kHz.
- `terrain/`, `textures/`: the terrain sets that paint the ground. Each
  material names its texture, the terrain class it stands for, its
  `scale` and, if it likes, a `normalMap` of the texture's size in the
  OpenGL convention (green toward the top of the image), which shades
  the bumps of its surface; Poly Haven's `nor_gl` and ambientCG's
  `NormalGL` maps are of that kind. The decals of a set also give the
  textures of the roads that `phantomEdit` lays along smooth curves; a
  road's texture should repeat seamlessly along its length.
- `models/`: Blender model scripts and render recipes, which
  `phantomArt render` and `phantomArt pack` turn into sprites of the
  view that `game.lua` names (`--both-views` makes both). A turning part,
  such as a turret, turns about the `pivot` that its recipe gives and
  sits on top of the parts below it.
- `videos/`: cut-scenes and panel videos as WebM files with AV1 pictures
  of 8 or 10 bits and Opus sound, with SRT subtitles per language beside
  them. Give them cues and a key picture every second or two, which
  ffmpeg writes with `-g`, so players can seek with the arrow keys; P
  pauses. A transparent video carries its opacity as a second AV1 stream,
  which `tools/video/muxAlphaWebm.py` joins to the colour (see
  `docs/decisions/tenthMilestoneVideo.md`).

## 5. Write the game's code

All of it runs inside the simulation, so it must be deterministic: no
floating point (use `PhantomFixed` from `phantom/fixed.h`), random
numbers only from the engine's functions, and nothing that depends on
memory addresses, the clock or files. Keep it in a folder of its own and
let `phantomCheckDeterminism` watch it.

- **Missions** (`phantom/mission.h`) react to events: the start, timers
  and intervals, units destroyed, buildings finished and units entering
  watched areas. They ask about the world, create units and buildings
  (finished, or rising as if placed, with or without the rules of
  placement), give orders, show messages and objectives, play sounds,
  music and videos, and decide who wins.
- **Computer opponents** (`phantom/opponent.h`) think every half second.
  They see only what their player sees and act only through orders,
  which go through the same checks as a human player's.
- **Components and systems** (`phantom/component.h`, `phantom/world.h`)
  give entities behaviour of the game's own. A component reads its
  parameters from a table of the same name in a definition, such as
  `regeneration = { amount = 1, every = 2 }`, and keeps a state per
  entity; a system visits the entities with its component at one of four
  slots of every tick.

- **Panels** (`phantom/panel.h`) are the one part outside the
  simulation: the window calls them every frame to draw boxes, texts,
  buttons and tooltips over the map, from what the local player sees.
  They give no orders, so they may use floating point, keep their own
  state and differ between players. The test game's ore panel in
  `tests/game/main.c` is an example.

Every piece of state the engine keeps for this code is a block of bytes
of a size the game states. The engine owns it, starts it with zeros,
saves it as it is and, for components, hashes it. It may not hold
pointers, and the code writes its fields directly instead of copying a
structure whose padding holds stray bytes.

## 6. Let players mod the game

Where the game opens a part with `modding`, players may change it with
mods: folders, or `.phm` files that `phantomPack mod` packs, given to the
game's program with `--mod`, in their load order. A mod's `mod.lua`
lists what it brings:

```lua
mod = {
    name = "heavyTanks",
    version = "1.0.0",
    requires = { "otherMod" },         -- must be given before this one
    definitions = { "tanks.lua" },     -- run after the game's files, in the same state
    maps = { "dunes" },                -- maps/dunes/ or maps/dunes.phx
    opponents = { "rusher" },          -- opponents/rusher.lua
    behaviours = { "regeneration.lua" }, -- behaviours/regeneration.lua
    assets = { "textures", "terrain", "sprites" } -- files or folders
}
```

A mod's assets, such as textures, terrain sets, sounds, music, fonts,
videos and sprites, are found before the game's: a mod adds new ones and
replaces the game's of the same path, and its files may also name the
game's. `phantomArt render --mod <folder>` and `phantomArt pack --mod
<folder>` render the models that the mod brings into its own sprites, and
`phantomEdit --mod <folder>` edits the mod's maps with its terrain sets.

Scripts run in the engine's deterministic sandbox: a `mission.lua`
beside a map adds a scripted mission, a Lua opponent plays like the C
ones, and behaviours give entities Lua components:

```lua
behaviour.component("regeneration", {
    slot = "afterCombat",   -- or afterCommands, afterMovement, beforeRemoval
    interval = 30,          -- ticks
    update = function(entity, parameters, state)
        world.heal(entity, parameters.amount)
    end,
})
```

A definition gives a type the component with a table of its name, such
as `regeneration = { amount = 5 }`. The behaviours' table `world` offers
`tick`, `random`, `unit`, `near`, `heal` and `damage`, in whole cells and
health points (`strategy/behaviour/behaviours.h`). The game's own code
always wins over a script of the same name. A mod that changes a part
the game keeps closed is refused with the reason. Active mods enter the
definitions hash, so saved games, replays and multiplayer games need the
same mods on every machine.

## 7. Examples

- `share/phantom/template` (in the repository `templates/game`): the
  smallest game, with one component of its own.
- `tests/game` in the engine's repository: the test game, with a mission
  in C and a Lua mission and opponent as mods.
- The proving ground, in a repository of its own: a whole small game with
  its mission and computer opponent in C.
