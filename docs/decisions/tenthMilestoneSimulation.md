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
