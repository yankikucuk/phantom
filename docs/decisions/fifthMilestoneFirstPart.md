# Decisions of the first part of the fifth milestone

## Context

The fifth milestone adds the computer opponent, saved games, audio and
video. Its first part holds the computer opponent and saved games, and the
owner decided that saved games come first, because the opponent's own
state must be saved as well. The owner also decided how they work. A saved
game is a `.phs` file of versioned sections, as `fileFormats.md`
describes: a header, the simulation, the mission, the opponents and the
interface. `--load file.phs` continues one, F5 saves quickly and F9 loads
the quick save, and the game saves itself every five minutes into the
player's folder, keeping the last three autosaves. The route finding's
work in progress is saved too, half-done searches included, so a loaded
game continues exactly like the game that was saved. A loaded game cannot
be recorded as a replay yet, and a saved game whose definitions differ is
refused with a clear message.

The owner decided the computer opponent as well. It is a Lua script that
only gives commands, which go through the queue like the local player's.
Each computer player has a sandboxed, deterministic Lua state of its own
that thinks every few ticks and keeps its state in `opponent.state`, which
saved games hold, and C helpers do the heavy work: a threat map, finding a
place for a building near the base, the nearest resource and the length of
a route. The first opponent, `standard.lua`, builds its base in order,
keeps its harvesters working, trains an army, defends its base, attacks in
waves and builds again what it loses. It does not cheat; it sees the whole
map until the sight system exists, but every question about the enemy
already passes a filter of what its player sees. Easy, normal and hard are
parameters of the same script. `--opponent 2=standard:normal` chooses an
opponent on the command line, and maps say nothing about it.

This document records the choices that the saved games and the opponent
needed, their measurements and the parts left for later.

## Decision

### What a saved game holds

A saved game must let the next tick run exactly as it would have run
without the save, and the tests hold it to that: a game that is saved and
loaded gives the same state hash on every later tick as the game played
straight through. The file therefore holds everything that a later tick
reads.

| Tag | Section | Written by |
|---|---|---|
| `HEAD` | The header: engine version, map, hashes of the definitions, the map and the mission, seed, tick rate, tick, date and an optional thumbnail | `src/engine/save/saveFile.c` |
| `SIMU` | The simulation: entities, economy, resource fields, building cover, neighbour grid and route finding | `src/strategy/simulation/worldState.c` |
| `QUEU` | The commands that wait in the queue for a later tick | `src/strategy/match/match.c` |
| `MISS` | The mission's runtime and `mission.state`, as the fourth milestone already wrote it | `src/strategy/mission/missionState.c` |
| `INTF` | The local player, the number of its next command, the camera's centre and the selection | `src/strategy/interface/interfaceState.c` |

The opponents' section joins the list with the opponent. The queue has a
section of its own because it belongs to the match and not to the world:
a command given on one tick takes effect on the next, so a game saved
between the two must keep it.

Every section has its own version, and the owner of a section reads every
version it knows, so later versions of the engine can upgrade old saved
games one section at a time. A section from a newer engine is refused
with a message that says so. The header comes first, so a list of saved
games can read it alone, and `saveFileReadHeader` does exactly that.

All numbers are written little-endian, field by field, by the
`ByteWriter` and `ByteReader` of `src/engine/core/byteStream.c`, which the mission
section used before and now shares. Structures are never written as raw
memory, because their layout differs between compilers and changes with
every new field, which would make upgrades impossible.

### The simulation section

The simulation is written in full: the pool of entity slots with their
generations and the order of the free slots, which decides the slots that
new entities take, every live entity with all its components, the
economy of every player, the resource fields, the number of buildings on
each cell, the neighbour grid, the queued route requests and every search
of the route finding.

Only the live entities are written. The slots of removed entities still
hold old values, but no system reads them, because every system first asks
the pool whether a slot is live.

The searches of the route finding mark each node with a stamp, and an
entry counts only when its stamp is the current one. A save therefore
writes only the entries of the current search, together with its open list,
and a restore clears the stamps and writes those entries back. This keeps
a saved game small even on the largest maps, where a search holds a
million cells. The chains in which searches trace their routes are left
out, because they only live within the call that traces. The planner, the
flow fields with their corridors and the costs of their corridor cells,
the cluster search and all three cell searches are saved this way, so a
search that was spread over several ticks continues on the next tick
exactly where it stopped.

The cluster map's graphs are the one part that is not written. They are a
pure function of the grid: an update rebuilds every border and cache it
touches completely, with the same functions that build the map at the
start. A restore therefore rebuilds the graphs from the restored grid and
then restores the marks of the clusters that wait for an update. On the
largest maps the graphs take tens of megabytes, which the rebuild saves.
The owner's decision asked for the caches to be saved completely so that
determinism is never at risk; the tests compare the rebuilt graphs with
the original byte by byte after every tick of the scripted game, which
gives the same certainty.

### A restore checks what it reads

A saved game may come from another player, and a damaged or crafted file
must never make the engine read or write outside its memory. Every count is
checked against its capacity, every entity type, owner, field, waypoint and
queued type against the definitions and the map, and every position that
a tick turns into a cell must lie on the map. The searches are checked
more deeply: every open node must sit where the positions say, and the
parents of every marked node must lead back to a start without a cycle,
because tracing a route follows them. The neighbour grid's lists must not
loop or share entries. Each section also carries a checksum over its tag,
version and bytes, so accidental damage is caught before any of this.

### Files and folders

A saved game is written under a temporary name and renamed when it is
complete, so a failed save never destroys the file it was meant to
replace. The quick save and the autosaves lie in the folder that SDL gives
each user for the game, named after the game's title, outside the game's
own folder. The autosaves take `autosave1.phs` to `autosave3.phs` in turn
after every five minutes of play, measured in ticks, so a paused or slow
game saves after the same amount of play. A short notice at the top of the
map says "Game saved", "Game saved automatically" or "Game loaded", or why
a save or a load failed.

A quick load may bring another map, so the window keeps its platform and
snapshots but gives every match a renderer of its own. When the quick
save cannot be loaded, the current game goes on and the notice says so.

From the command line, `--load file.phs` continues a saved game and
`--save file.phs` saves the game that a headless run ends with. `--ticks`
now names the tick at which a run stops, so a loaded game counts on from
its own tick. A loaded game cannot be recorded or replayed, as decided, and
a replay cannot be saved, because a replay's commands come from its file.

### The computer opponent

An opponent runs inside the match, after the tick and the mission, every
half second of play, and each player on a tick of its own within that half
second, so two opponents never think on the same tick. It reads the world
but never writes it: the world is handed to it as a constant, and every
order the script gives becomes a command for the next tick, numbered with
the player's own sequence numbers and checked by the simulation like any
other. One thought gives at most 32 commands. Because the commands go
through the queue, a replay records them, and a replay plays back without
running any opponent at all; a replay or a saved game that is given
opponents on the command line is refused, since it brings its own.

The runtime lives in `src/strategy/opponent/opponent.c` and `opponentApi.c`, beside
the mission's, and it uses the same host: Lua's deterministic mode, a
memory cap of 32 MB and a budget of two million instructions per thought,
four times a mission's tick, because it thinks fifteen times less often.
An error ends only the handler that raised it, and the next thought runs
again. Its random numbers come from a stream of the player's own. The
writing and reading of saved script tables moved from the mission into
`src/engine/script/stateValue.c`, which both share.

The script defines `opponent.onStart()` and `opponent.onThink()`. The table
`opponent` tells it its player, its difficulty, the tick rate and the tick
and gives it random numbers; the table `world` answers questions and takes
orders. The full list heads `src/strategy/opponent/opponentApi.c`. Entities appear as
tables like a mission's, with the maximum health added, and the player's
own units also say whether they move and whether they have a target.
`world.typeInfo` describes a type from the definitions, with its costs,
producers, prerequisites, power and its damage per second as firepower, so
a script can reason about a game it was not written for, although
`standard.lua` names the proving ground's types.

The C helpers are in `src/strategy/simulation/worldQueries.c`, because they are
plain questions about the world and use no Lua. A placement is searched
ring by ring around a cell and must pass the simulation's own check, and
it also keeps a free cell around the footprint, so that an opponent never
walls its units in. The nearest resource field is measured by straight
distance. The threat map adds the damage per second of every enemy the
player sees, buildings without power excepted, into squares of eight by
eight cells and is built at most once per thought, when it is first asked
for. A route's length is searched with a finder that belongs to the
opponent, never the world's, so asking changes nothing that a saved game
or the next tick depends on; the search gives up after 40,000 cells.

The filter of what a player sees is a set of entity slots that every
question about the enemy, the threat map included, respects. It holds
every entity until the sight system fills it.

### The standard opponent

`games/proving/opponents/standard.lua` builds a power plant, barracks, a
refinery, more power, a vehicle factory, outposts and a third power plant,
in that order, and whenever a building of the plan is missing it builds it
again, power first when the base runs short. It places finished buildings
near its yard, keeps a harvester for every refinery, sends idle harvesters
back to the nearest ore, and lets every idle factory train the strongest
unit it can afford while keeping money back for the base. When enemies
come within twelve cells of the base, the units that are not on a wave
attack the nearest of them. Otherwise it gathers its army into waves.

The difficulty sets how often the opponent acts on its thoughts, when its
first wave may leave, how large the army must be, how many outposts it
builds, how much money it keeps back and its courage. Courage compares the
army's firepower with the enemy's around the target: an easy opponent
attacks at half the enemy's strength, a normal one at equal strength and a
hard one only at one and a half times it, and a hard opponent also pulls a
wave home when it starts losing. A first version without this comparison
let the hard opponent rush early and lose its army to the defences; with
it, the hard opponent beat the normal one from either side of the test map
in games of fifteen minutes.

The script keeps everything that changes between thoughts in
`opponent.state`: how many thoughts it has had and the current wave with
its members and target. Its other tables are constants or caches of the
definitions, which come out the same after a restore.

### Opponents in saved games

The section `OPPO` holds, for each opponent, its player, the name of its
script, its difficulty, the hash of its script and what the runtime wrote:
its random numbers, its next sequence number and `opponent.state`. A load
reads the same script from the game's `opponents` folder and refuses a
saved game whose opponent's script has changed, as it does for missions.
A script's name may only hold letters and digits, so it cannot reach
outside that folder.

Later, games came to write their opponents in C (`engineSdk.md`). A
match looks for the game's opponent of the name first and for a script
only after it; the hash of an opponent in C is made of the game's name
and version and the opponent's name. From the second version of the
runtime's part, a byte after the sequence number says whether the table
of a script or the block of bytes of an opponent in C follows.

## Measurements

These figures were measured on the development Mac with the default
preset; other machines will differ.

| Measurement | Result |
|---|---|
| Saved game of the crossing after 300 ticks | 56 KB |
| Saved game of the test mission after 1000 ticks | 52 KB |
| Saving the simulation, 256 by 256 cells, 800 units, busy route finding | 1.8 ms on average |
| Restoring the same simulation, the rebuild of the cluster map included | 14 ms on average |
| Largest simulation section of that map | 2.0 MB |
| Damaged copies of a save that the restore refused | 2599 of 3000; the rest ran on without harm under the sanitizers |
| Headless crossing, 9000 ticks, without opponents | 0.95 to 1.01 seconds |
| The same with two opponents playing each other | 1.23 to 1.26 seconds, about 0.2 ms per thought |
| Two opponents, normal against hard, five minutes | each built 5 or 6 buildings; 23 entities were destroyed |

## Consequences

Games can now be saved and continued anywhere, and computer opponents
play any player of a map, two of them each other. These parts were left
for later:

- The thumbnail in the header. The format holds one, but the window
  cannot read its own frame back yet, so saved games have none.
- A screen that lists saved games and lets the player name, choose and
  delete them; the header can already be read alone for it.
- Compressing saved games. A busy map of 256 by 256 cells takes 2 MB, most
  of it the costs of ready flow fields, and the largest maps would take
  tens of megabytes.
- Recording a replay from a loaded game, which needs a replay that starts
  from a saved state.
- Upgrading old sections, which needs the first change of a section's
  version.
- Opponents that see only what their player sees, which waits for the
  sight system; the filter is in place.
- Choosing opponents in a map, a mission or a menu, and missions that
  start opponents of their own.
- Attack-moves and formations for waves, which need new commands; a wave
  attacks one target at a time and fights what it meets on its own.
- A standard opponent that knows nothing of the proving ground's types and
  reads everything from `world.typeInfo`, for games built on the engine
  that do not bring their own opponent.
