# The tenth milestone: the simulation track

## Context

The tenth milestone ran in parallel tracks. This one took four items of
the simulation that the owner decided: power plants that lose power with
their health, buildings that missions create, maps of the largest size
the engine promises, and units that start moving while their detailed
route is still being planned. All four work on the toolkit's systems and
name things of the genre, so they live in the strategy layer
(`src/strategy`), by the criterion of the ninth milestone's Context. Each
change that a game's data turns on enters the definitions hash only when
a game uses it, so other games keep their hashes and their replays.

## 1. Damaged power plants make less power

| Part | Layer | Where |
|---|---|---|
| The `powerFollowsHealth` field of a building | Toolkit | `strategy/simulation/definitions.h`, `strategy/data/economyDefinitions.c` |
| The power a standing building makes | Toolkit | `strategy/simulation/factorySystem.c` (`powerOf`) |

A building may say that its power follows its health:

    building = { width = 2, height = 2, power = 100, powerFollowsHealth = true },

Such a building makes the share of its power that its health is of its
maximum, `power * health / maximum` in 64-bit integers, rounded down.
Rounding down was chosen over rounding to the nearest because the result
then never exceeds the whole power, a plant reaches its full power only
at full health, and a plant on its last fraction of a point gives
nothing, which reads as "about to fall" on the sidebar; it also needs no
correction for negative numbers, since only makers are scaled. A plant of
100 power at 65.5 of 100 health makes 65, and at 0.9 none. The same
integer division runs on every machine, and the health it reads is
already saved, so nothing new enters the saved game and the world state
version stays.

Buildings that use power always use all of it: a damaged barracks costs
the same power as a whole one, as the owner decided. A type without a
maximum health makes all its power, so the division cannot fail.

The flag is a capability that a game's data turns on and defaults to
off, which is the behaviour of every earlier version. It enters the
definitions hash only when a building sets it, so games that do not use
it keep their hashes and the replays recorded with them. The test game
turns it on for its power plant, which changes that game's own hash; its
replays are recorded fresh by the tests, and the headless record and
replay tests and the saved games of `savedGameTest` play on as before.

The sidebar shows "used / made" and fills its bar with the used share of
what is made; it reads the summary of the simulation, so a damaged plant
lowers the second number and can turn the line red without any change to
the interface. Computer opponents read the same numbers
(`world.power()`, `phantomOpponentPower`), so behaviours that build plants
when power runs short now also react to damaged plants, which is what
the numbers mean.

The alternative of scaling production in steps (full power above half
health, half below, as some classic games do) was set aside: it is a
special case of a share, and a game that wants steps can still have them
with the game's own components. `productionTest` checks the share at
full health, at 65.5, at the last fraction of a point and without the
flag; it fails when the share is not applied. `definitionsTest` checks
that the test game loads the flag and that the flag joins the hash.

## 2. Missions create buildings

| Part | Layer | Where |
|---|---|---|
| Creating a building outside the factories (`worldCreateBuilding`) | Toolkit | `strategy/simulation/buildCommands.c`, `strategy/simulation/world.h` |
| The mission action and `world.createBuildings` in Lua | Toolkit | `strategy/mission/missionActions.c`, `strategy/mission/missionApi.c` |
| `phantomMissionCreateBuilding` for missions in C | Public interface | `include/phantom/mission.h`, `api/mission.c` |
| Version 3 of the Lua interfaces | Toolkit | `strategy/data/luaInterface.h` |

A mission creates a building with

    local ids = world.createBuildings(1, "refinery", 40, 12,
        { underConstruction = true, checkRules = true })

The cell names the south-western cell of the footprint, which is how a
map's author counts cells and needs no knowledge of how the toolkit
centres a footprint. The call returns a list, as `world.createUnits`
does: the new building's id, or nothing when the place is refused. A
refused place is no error, because a mission often cannot know whether a
unit has walked onto the spot; a wrong argument (no such player, a type
that is not a building, a cell off the map, options that are not a
table) raises one, as the other actions do.

The simulation has no construction state: a building is finished in its
factory and appears whole when it is placed, and the rise of the ninth
milestone's C4 is drawn by the renderer from the event of a placed
building. So the two ways of appearing are the two the toolkit already
had. A building under construction appears as a placed one does: it
reports that it was finished, so the renderer raises it from the ground
and the audio plays the placing sound, and it brings its free unit, as a
refinery its harvester. Without the option it stands at once, as the
buildings of a map do at the start, without an event and without a free
unit. Both count for their owner's power and tech tree at once. A
mission does not hear `onBuildingFinished` for the buildings it creates
itself: the script already holds their ids, and before this change a
handler that created one would have been called again from within the
same pass over the events, while a timer that created one would not
have been, which no author could rely on. The mission now handles only
the events that the world's tick reported.

With `checkRules` the place must satisfy what a player's placement must:
buildable terrain and the placement distance from one of the owner's
buildings. Without it, the default, missions build where they please, as
`world.createUnits` already ignores production. Some things refuse a
place whatever the options: a footprint that leaves the map, another
building, a resource that is left in a cell and a unit on the ground. A
building on top of a unit would trap it, and one on a field would bury
resources that harvesters still head for; both would break the
simulation rather than a rule of the game. Flying units never refuse a
place, as for players. Nothing is paid, as for units.

The C interface mirrors Lua, as `engineSdk.md` asks:
`phantomMissionCreateBuilding` takes a `PhantomBuildingOptions` and
returns the id, or 0. It creates one building, so it returns an id rather
than filling an array. Adding a function raised the Lua interface to
version 3; mods that state version 2 keep working, and the reference was
regenerated.

Computer opponents and behaviours were left as they are. Opponents build
through production and the place command, like a player, so they stay
fair; a behaviour acts on its own entity. Neither has a use for buildings
from nowhere that the owner named.

`missionTest` checks every refusal, both rule modes, the two ways of
appearing, the free unit, the power of the new plants and that the
mission does not hear of its own buildings; the last check fails when
the mission walks the events that its handlers add. `nativeMissionTest`
checks the C function, its event and its refusal as an error.

## 3. Maps of 512 by 512 cells

| Part | Layer | Where |
|---|---|---|
| The largest map, `WORLD_MAX_EDGE` and `MAP_MAX_EDGE` | Toolkit | `strategy/simulation/world.h`, `strategy/data/mapLoader.h` |
| The refusal of larger maps, from a folder or a package | Toolkit | `strategy/data/mapLoader.c` (`readSize`) |
| Resource fields sized by the map, and their index | Toolkit | `strategy/simulation/world.c`, `strategy/simulation/harvestSystem.c` |
| The test that loads and plays the largest map | Tests | `tests/largestMapTest.c` |

The owner set the largest supported map at 512 by 512 cells, half the
edge that `terrain.md` once allowed. Every limit was looked for that kept
such a map from working or made it slow; this is what was found and what
became of it.

- **Cells of resources.** The world and the map loader took at most 16384
  cells with resources, a sixteenth of the largest map, and refused a map
  with more. The list of fields is now sized by the map, so every cell may
  hold resources (`WORLD_MAX_RESOURCE_CELLS` is the cells of the largest
  map), and a small map no longer reserves room for 16384 fields. The
  editor's resource brush and the package reader follow the same limit.
- **The search for the nearest field.** A harvester that looked for a
  field walked the whole list, and before that cleared a bit for every
  possible field and walked every entity to mark the claimed ones. The
  fields now carry an index: the map is cut into squares of 16 cells, as
  the clusters are, and the fields of each square lie together. A search
  weighs the squares in rings around its point and stops once a ring lies
  farther than the nearest unclaimed field found; only when every field is
  claimed does it weigh them all, as before. A field wins when it lies
  nearer, or as near and earlier in the list, which is exactly the choice
  of the old walk, so replays and saved games play as they did. The index
  follows from the cells and is built when the fields are set or restored,
  so nothing is saved and the world state version stays. The claim marks
  are one bit per field in the world's arena, set before a search and
  cleared after it by the same walk over the entities. A k-d tree and
  squares kept apart for every resource type were considered; the k-d tree needs a
  rebuild or a skip list when fields empty, and buckets per type would
  multiply the index by the resources while games have one or two, so the
  plain squares won. `economyTest` compares the index with a walk over the
  whole list on a map of 90 by 70 cells, whose edges are no multiple of
  the squares, with scattered and emptied fields, ties and more
  harvesters than fields; it fails when a ring is cut short by one square.
- **Snapshots.** `WorldSnapshot` copies the amounts of the fields, only
  as many as the map has, but its array is sized for the largest map, so
  a snapshot grew from 0.59 to 1.06 MB. The application keeps two of them,
  and copying one takes about 0.02 ms on the largest map, so the fixed
  array stays rather than becoming memory that the snapshot would have to
  share with the world.
- **Route finding.** Its tables are sized by the map, not by fixed
  limits, and no index into them is narrower than 32 bits, so a map of 512
  by 512 cells works as `largeMapTest` already showed. On that map the
  three cell searchers take 24 MB (32 bytes per cell each), the flow
  fields 8 MB, the cluster tables 4.25 MB per movement class, the fog of
  war 2 MB for eight players, the heights 2 MB and the fields with their
  index 3.25 MB: 56.6 MB for the world with two movement classes, about
  82 MB with the eight that definitions allow. The concern of
  `thirdMilestoneFirstPart.md` was a map of 1024 by 1024 cells, four times
  this; with the edge capped at 512 the figure is bounded, and nothing was
  shrunk. Searching inside one cluster with arrays of one cluster's size
  would save 8 MB, but it would change how every search inside a cluster
  numbers its cells, which is not worth it at this size.
- **The map loader and the editor.** `MAP_MAX_EDGE` was 1024. It is now
  `WORLD_MAX_EDGE`, 512, and `worldCreate` refuses a larger world as well.
  A map.lua or a package whose description is larger is refused with
  "a map has at most 512 cells along each edge, but this one has 513 by
  8", before any cell is read. The editor's sizes use the same limit. Its
  rule that maps wider than 512 cells take two material weights per cell
  instead of four can no longer apply; it was left to the drawing side,
  which owns the weights.
- **Saved games and replays.** Their formats did not change: the field
  list was always written with its count, so older saves read as before,
  and only the accepted count grew. No version was bumped.
- **Entities.** `WORLD_MAX_ENTITIES` stays 4096. It bounds armies, not
  maps, and a larger number would grow every per-entity array and every
  snapshot for small maps as much as for large ones.

`largestMapTest` writes a map of 512 by 512 cells as a `.phx` package into
a copy of the test game's data (the fixture `largestMapCopy`), with ore in
every other square of 16 cells outside the bases, 122764 cells of it, a
ridge of rock across the middle, and four bases with a yard, a plant, two
refineries, 24 harvesters and 80 riflemen each. It loads the map by name,
lets four computer opponents play 2400 ticks, saves at tick 1200, loads
that save and checks that it follows the original's hash on every tick,
lets 256 new harvesters search at once, and checks that a map of 513
cells is refused from a folder and from a package. Its first argument
caps the cells of ore, which measured the engine before the change.

The figures come from the development Mac with the default preset while
the other tracks of the milestone were building, at a load of about 30
on 18 cores, so times varied between runs; the ranges are the runs made.

| Measurement on the map of 512 by 512 cells | Before | After |
|---|---|---|
| Cells of ore the map may hold | 16384 (14328 in the test) | all, 122764 in the test |
| World memory | 53.5 MB | 56.6 MB |
| Snapshot | 0.59 MB | 1.06 MB |
| 256 harvesters search at once, walking the whole list of 14328 fields | 15 to 30 ms | |
| The same, walking 122764 fields (limits raised, no index) | 102 to 244 ms | |
| The same with the index, 122764 fields | | 5.7 to 7.8 ms |
| Longest tick of the game, 96 harvesters, 122764 fields | 41 to 135 ms (the first tick, when all search) | 7.5 to 8.6 ms in the calmer runs |
| Average tick of the game | 0.45 to 1.1 ms | 0.6 to 1.3 ms |
| Starting the match, loading the save | 180 to 270 ms, 340 to 410 ms | 170 to 280 ms, 330 to 700 ms |
| Saved game at tick 1200 | | 43 KB with 14328 cells of ore, 207 KB with 122764, written in 31 to 86 ms |

Most of a search's remaining cost was then the two walks over the 4096
entity slots that set and clear the claims, not the fields. The review
that followed (see `tenthMilestone.md`, the review) walks the list of
harvesters instead, and 256 harvesters now find their fields in about
1.2 ms.

## 4. Units walk while they wait for their route

| Part | Layer | Where |
|---|---|---|
| The legs of waiting units and their budget | Toolkit | `strategy/simulation/routeSystem.c` (`findLegs`) |
| Walking a leg | Toolkit | `strategy/simulation/movementSystem.c` (`walkLeg`) |
| The rule in the world, the saved game and the replay | Toolkit | `strategy/simulation/world.h`, `worldState.c`, `strategy/replay/replay.c`, `strategy/match/match.c` |

The route planner works on one request at a time, so a unit ordered while
it is busy waited in the queue and stood still, sometimes for hundreds of
ticks; `routeFinding.md` asked that it move meanwhile. Now a unit whose
request waits walks a leg toward its goal: a search inside the square of
16 cells around it, to the cell of the square nearest the goal, or to the
reachable cell nearest that one when it cannot be reached. At the leg's
end it takes the next leg from there. When its own plan begins, the unit
stops its leg and the plan starts in the cell where it stands, so the
route it gets fits where it is and it still arrives. A leg that would
bring it no nearer, at a wall or in a pocket, or one on which it stalls
for two seconds, leaves it waiting in place until its plan comes; it does
not ask for a route again, because its request is already queued.

The legs come from the route system after the planner and the flow fields
have spent their budget, in the order of the slots, with a budget of their
own of 4096 nodes a tick; a leg once begun is finished, which its square
bounds to 1089 cells. So the legs never slow the planning of routes, and
the order of the slots makes them the same on every machine. They use the
search that serves the searches inside one cluster, which always finishes
at once. A unit on a leg counts as moving in the snapshot, so it is drawn
walking.

The literal coarse route was weighed and set aside. A waiting unit has no
coarse route: the planner finds one only when the unit's turn comes, and
giving every waiting unit its own would mean a search of the cluster graph
for each, a large share of what a whole plan costs and, with a thousand
orders, a queue of its own, so the units would wait for that queue
instead. Walking along the coarse route of the plan in progress would not
help either, because a plan keeps the start cell it began with, and a unit
that walked away from it would have to come back. Straight lines toward
the goal were set aside too: they walk into rock. The legs are greedy, so
a unit may walk into a pocket that its route then leads it out of; it
always arrives, and in the open, which is where most units wait, it walks
the way its route will take.

The leg is kept in the fields that a route already uses (its waypoints,
the next waypoint and the route end, which the saved game already holds),
and a unit that waits in place has a new flag, `waitsInPlace`. Whether
waiting units walk at all is a rule of the world, `waitingUnitsWalk`:
every new game has it; a saved game of the sixth version of the simulation
section, and a replay of a version before the seventh, go on without it,
as they were played. The simulation section rose to version 7 (the rule
and the flag of every living entity, at the end of the section), and the
replay format to version 7 with the same layout. Replays recorded by the
engine before this change, a 300-tick game on the crossing and a
6000-tick game of two opponents on the skirmish map, still verified
every hash; in games that small the planner never keeps a unit waiting
past its tick, so no leg is ever needed there.

`waitingWalkTest` splits a field of 192 by 64 cells with a wall of rock
whose only gap lies in the north and orders 1152 units one by one into a
closed box of rock beyond it, which keeps the planner busy for about two
hundred ticks. A unit ordered then is on its way within the same tick,
stands at the wall where its legs end, gets its route 193 ticks later and
arrives; a second unit, whose goal lies on its own side, walks there
before its route is planned. A world of the old rule leaves the unit
standing. A world saved while units walk their legs restores into another
that saves the same bytes and follows its hash for 600 ticks, and the
same section without its last block reads as the sixth version, without
the rule. The test fails when the legs are switched off. `largeMapTest`
now counts a single order as planned once its unit no longer waits,
because a unit that walked to its goal may arrive in the tick its route
comes.

| Measurement, `largeMapTest`, 1000 single orders and 8 groups on 512 by 512 cells | Standing | Walking |
|---|---|---|
| Average tick over 900 ticks, three runs each, alternating, load about 39 on 18 cores | 1.92 to 2.10 ms | 2.01 to 2.30 ms |
| Tick by which the thousand single routes were planned | 330 | 319 |

The difference in tick time lies within what the load let vary between
runs.

## Limits

- Legs are greedy and blind to the cluster graph: in a maze a waiting unit
  may walk the wrong way first. Its route then leads it back.
- A unit whose plan is under way stands until the plan ends, usually one
  tick and at most as long as one plan takes within the budget.
- Power that follows health scales makers only; consumers always use
  their whole power, as decided.
- Missions do not hear `onBuildingFinished` for buildings they create.
- The world of the largest map takes 56.6 MB with two movement classes
  and about 82 MB with eight; the cell searchers were not shrunk.
- Multiplayer games between a build with this milestone and one without
  it would part ways once a unit walks a leg, as with any change to the
  simulation; a host refuses a machine whose engine version differs, so
  that version rose to 0.2.0 when the milestone was merged.
