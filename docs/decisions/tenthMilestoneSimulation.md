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
