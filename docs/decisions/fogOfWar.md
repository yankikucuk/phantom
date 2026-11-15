# Sight and the fog of war

## Context

The sight component was loaded from the first playable slice on, but no
system used it: every player saw everything. The owner decided how sight
and the fog of war work, as part of the work that followed the first part
of the seventh milestone.

## Decision

### In the simulation

The simulation keeps, for every player, a byte of bits for every cell:
whether one of the player's entities sees it now, whether the player has
ever seen it, and whether a mission has revealed it for good, which counts
as seeing it. Once in five ticks, at the end of the tick, the sight system
clears what every player sees and marks, for each entity with sight, the
cells whose middle lies within its range as seen and explored for its
owner. All of it is in whole cells and fixed point, in the order of the
entities, so every machine of a multiplayer game sees alike. Hills hide
what lies behind them, as the section on heights below describes.

A player sees its own entities always, and another's when it sees the
entity's cell or, for a building, any cell of its footprint. An enemy is a
target only while its shooter's side sees it, so a tower cannot shoot what
its side does not see. The counts of explored cells stand for the grids in
the state hash, because they change exactly when the grids do and cost
nothing to hash; saved games keep the whole grids in the third version of
the simulation's section, and older saved games load with the fog off, as
they were played.

### Switching it off

The fog of war is on unless the game's `game.lua` says `fogOfWar = false`
or the match is started with `--no-fog`. A replay records whether the fog
was on, in the fourth version of its header, and plays back the same; the
lobby of a multiplayer game carries the host's choice to every machine.

### Computer opponents

A computer opponent sees only what its player sees, so it plays as fairly
as a human: the questions about enemies answer only for those in sight,
and `world.explored(x, y)` and `world.seen(x, y)` tell what the player has
seen. The standard opponent remembers the enemy buildings it has seen,
forgets one once it sees the place empty, and sends a wave to the nearest
remembered building or, knowing none, to the unexplored place farthest
from its base.

### Missions

`mission.revealArea(name, player)` shows a named area of the map to the
player, or to every player without one, for good. The test mission shows
its pass to the player, so the player knows where to go.

### On the screen

The game publishes the local player's grid after every tick for the parts
that only read snapshots. The renderer draws cells never seen black and
cells seen before dimmed, hides enemy units and projectiles out of sight,
and keeps drawing an enemy building where it was last seen until its place
is in sight again; the interface cannot pick or attack what is out of
sight; and sounds out of sight are not heard, except the player's own. A
replay shows everything.

### Heights

The owner then asked that heights block sight. The world keeps the
ground's height at the middle of every cell. An entity's eye stands
`sightEyeHeight` above the ground it stands on, one world unit unless the
game's `game.lua` says otherwise, and a cell within its range is seen only
when no ground between the eye and the cell's middle rises above the line
between them. The line is sampled at even steps, one per cell of the
larger of its two distances, against the height at the middle of the cell
each sample falls in; the eye's own cell and the target never block.
Everything is fixed point with divisions that round toward zero, so every
machine sees alike. A unit in a valley therefore cannot see past a ridge,
and one on the crest looks down both sides. Cliffs hide nothing by their
class: a cliff hides what its height hides.

A map without heights skips the test, so flat games, their replays and
their hashes are as they were. The eye height joins the definitions' hash
only when a game sets one of its own, for the same reason. A game recorded
or saved before this rule plays on without it, as it was played: replays
reached their fifth version, and the world's section of saved games its
fourth, which stores whether hills hide anything.

Writing the test brought up an older fault: a world saved before its
first tick could not be restored, because the lists of its neighbour grid
began as the arena's zeroes, which read as entity 0 following itself. The
lists now begin empty, and `worldStateTest` restores a world saved before
its first tick.

### Soft edges

The owner then asked for soft edges. The fog is still drawn last, over
the ground, the fields, the decals and the entities, so nothing on the
ground can show through the black. Its quads, though, no longer cover
whole cells: each joins the middles of four neighbouring cells, and each
corner takes the fog of its cell, none, dim or black. The graphics card
blends the corners across the quad, so the fog fades over one cell, from
the middle of the last cell in sight to the middle of the first one out
of it. Along the map's edges the quads reach out to the edge with the fog
of the cells there.

A texture of the fog sampled in the terrain shader was the first plan,
but the fields, decals and remembered buildings are drawn after the
terrain and would have shown in the black, so it was dropped. Which
entities are hidden still follows the cells; only the picture is softer.
The outline still follows the cells that are in sight, so it keeps its
steps, only blurred. `renderTest` checks the fade along a row of open
ground against the same row without the fog.

## Postponed

- Soft edges of the fog, drawn from a texture rather than by cells.
  (Done by blending between the cells' middles; see Soft edges above.)
- Sight that heights and cliffs block. (Done for heights; see Heights
  above. Cliffs block only by their height.)
- A minimap, which would show the explored map. (Done; see
  `docs/decisions/minimap.md`.)
- Choosing whose view a replay shows. (Done in the ninth milestone, E5.)
