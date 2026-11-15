# Decisions of the first playable slice

## Context

The second milestone turns the skeleton into a first version that can be
played. The earlier decisions describe where the engine is heading, but
building the slice required a number of smaller choices that they do not
cover. This document records those choices and the reasons behind them,
together with the parts that were left for later.

## Decision

### The script host and its sandbox

All Lua code of the engine lives in `src/script`. The rest of the engine
runs scripts and reads the tables they leave behind through
`engine/script/script.h`, which keeps the Lua interface out of every other layer.

Every Lua state is sandboxed in the same way. Only the base, coroutine,
math, string, table and utf8 libraries are opened, so io, os, package and
debug never exist. The base functions `dofile`, `loadfile` and
`collectgarbage` are removed, and so is `string.dump`. The function `load`
is replaced by a wrapper that always passes the mode `"t"`, so binary
chunks never load. The math library's `random` and `randomseed` are
removed from every state, because that generator is seeded randomly.

States that run inside the simulation additionally use the deterministic
mode of Lua and lose `math.pi` and `math.huge`. This closes the gap that
the first milestone left open.

Each state has a memory cap, enforced by its allocator, and an instruction
budget, enforced by a count hook that runs every 1000 instructions. Once
the budget is spent, the hook runs after every single instruction and
raises the error each time, so a script cannot escape the limit by
catching the error with `pcall`. The budget is refilled explicitly, which
lets a later mission host refill it once per tick.

Tables are read with raw access, so reading never runs script code. Reads
happen outside a protected call, where a failed allocation would end the
program, so the allocator grants reads a small reserve beyond the cap.

### Decimal numbers in definitions

Definitions and maps are read in loading states, which are sandboxed but
not deterministic, so authors can write decimals such as `speed = 1.5`.
The host converts each number once, while it loads, by scaling it by
65536 and rounding to the nearest step. Scaling by a power of two is
exact, so the only rounding is the final step, and it is the same on
every machine that parses decimals correctly. The definitions hash in
every replay would reveal any machine that did not. The simulation itself
never sees a floating-point number.

### Game folders and the test game

A game is a folder with a `game.lua`, which gives the title, the tick
rate, the view and the list of definition files to run in order. The test
game is `games/proving`. Its definitions describe the terrain classes,
the movement classes, two units and one building, with every speed,
range and duration written per second and in cells.

Entity types list their components as tables, and a component that is
listed must be complete. Each type also names a placeholder shape for the
renderer, because the renderer must not guess the shape from a name. The
inheritance of definitions, where one definition builds on another, is
left for a later milestone.

### Maps

A map is a folder under `maps` that holds `map.lua`. The file gives the
title, the size, the players with their colours, the starting units and
the cell layer. The cell layer is written as rows of characters together
with a legend that names the terrain class of each character, and the
first row is the northern edge.

The terrain decision places the cell layer in a compressed binary file,
`terrain.bin`, inside a zip package with the extension `.phx`. Nobody can
edit such a file by hand before the map editor exists, so the text rows
stand in for its logic section until then. Heights are not stored yet,
because every map of the slice is flat.

### Entities and systems

Entity handles come from a pool whose items are small records with the
component bits and the dying flag. Position, facing, owner, entity type
and health live in arrays indexed by the handle's slot, and so do the
movement and weapon components. Every system walks the slots in index
order. The systems run in this order: commands, route finding, movement,
separation, weapons, damage and removal.

Ticks are numbered from one. The tick that raises `World.tick` to n is
tick n, and a command for tick n is applied at its start. In a game for
one player the interface schedules its commands for the tick after the
current one.

### Commands

A command holds up to 64 entities, and the interface splits a larger
selection into several commands. The binary form is 30 bytes plus four
bytes per entity, in little-endian order. The queue hands out the due
commands ordered by player and then by sequence number.

The simulation ignores a whole command when its player, type, flags or
target are invalid, or when it names an entity of another player. A stale
handle only drops that entity, because a selected unit that died a moment
ago is normal and not a sign of cheating. An entity that lacks the
component a command needs is dropped in the same way.

A group that is sent to one point receives goals spread out in square
rings around it, as far apart as its widest member is wide, so the units
do not fight over a single point.

### Route finding and movement

A* runs on the grid with eight neighbours, without cutting the corners of
cells that cannot be entered. Costs enter the search in sixteenths of the
terrain cost, with steps weighted ten straight and fourteen diagonally.
The searches of one tick may take 4096 cells from their open lists in
total, and a search that needs more continues on the next tick. A route
keeps 32 waypoints, which are the cells where it turns, and a longer
route is searched again from where the unit stands once the waypoints
are used up. A goal that cannot be reached leads to the reachable cell
closest to it.

The hierarchical search, the cluster cache and the flow fields of the
route finding decision are left for the third milestone. On the small
test map a plain search finishes within one tick.

A unit turns toward its next waypoint at its turn rate and moves only
while it faces its way within 45 degrees. Its speed is divided by the
cost of the cell it stands on. Local avoidance pushes overlapping units
apart: each unit of an overlapping pair takes half of the overlap, all
pushes are measured before any is applied, and a push never enters a
cell that the unit cannot enter. A unit that makes no progress for two
seconds stops when it is close to its goal and searches a new route
otherwise.

### Combat

Weapons hit at once, without projectiles. Shots add to a damage total
that the damage system subtracts after all weapons have fired, so every
shot of a tick lands, whatever the order of the shooters. Idle units look
for the closest enemy within range once every eight ticks. A unit that
was ordered to attack follows its target until it is in range. A moving
unit does not fire, and a move order cancels an attack. Entities die at
zero health and are removed at the end of the tick.

The sight component is loaded, but the sight system and the fog it would
draw are left for a later milestone, because they would double the size
of the renderer work in this one.

### Replays

A replay with the extension `.phr` starts with a header that holds the
format version, the tick rate, the seed, the definitions hash, a hash of
the map, the interval between stored hashes and the name of the map. Records for the commands of a tick, for
a state hash and for the end follow. A hash is stored once per second of
play. A replay recorded with other definitions or another version of its
map is refused before it starts.

### Drawing the slice

The renderer draws each frame into an image in main memory, and the
platform uploads that image and blits it onto the window once per frame.
Blitting one rectangle at a time, as the first milestone did, starts a
render pass per rectangle, which is far too slow for a map of cells and
dozens of units. Drawing on the processor needs no shaders, so the choice
of a shader toolchain stays open for the sprite renderer.

The camera is a separate module that converts between world and screen
positions, and both the renderer and the interface go through it.
Picking casts the ray under the mouse against the ground, which is a
plane at height zero for now. The isometric view will be another
projection of the same camera.

### Command line

The option `--tick-rate` of the first milestone is gone, because each
game now sets its rate in `game.lua`. The options `--game`, `--map`,
`--record` and `--replay` are new.

## Consequences

The slice can be played and recorded, and its replays are checked tick by
tick against their stored hashes. These items remain open and are listed
in the roadmap: the zip packaging of maps and the binary terrain file,
the inheritance of definitions, hierarchical route finding with flow
fields, the sight system, projectiles, and fuzz tests for the definition,
map and replay readers.
