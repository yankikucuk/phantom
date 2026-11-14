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

This document records the choices that the saved games needed, their
measurements and the parts left for later. The computer opponent will be
added to it when it is built.

## Decision

### What a saved game holds

A saved game must let the next tick run exactly as it would have run
without the save, and the tests hold it to that: a game that is saved and
loaded gives the same state hash on every later tick as the game played
straight through. The file therefore holds everything that a later tick
reads.

| Tag | Section | Written by |
|---|---|---|
| `HEAD` | The header: engine version, map, hashes of the definitions, the map and the mission, seed, tick rate, tick, date and an optional thumbnail | `src/save/saveFile.c` |
| `SIMU` | The simulation: entities, economy, resource fields, building cover, neighbour grid and route finding | `src/simulation/worldState.c` |
| `QUEU` | The commands that wait in the queue for a later tick | `src/match/match.c` |
| `MISS` | The mission's runtime and `mission.state`, as the fourth milestone already wrote it | `src/script/missionState.c` |
| `INTF` | The local player, the number of its next command, the camera's centre and the selection | `src/interface/interfaceState.c` |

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
`ByteWriter` and `ByteReader` of `src/core/byteStream.c`, which the mission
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

## Consequences

Games can now be saved and continued anywhere, and the opponent's section
will follow the same pattern. These parts were left for later:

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
