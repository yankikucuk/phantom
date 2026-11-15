# Lua scripting for missions, mods and the computer opponent

> **Changed later.** Games are written in C and Lua is only for mods, where a
> game allows them (`engineSdk.md`). Missions and computer opponents are
> the game's C code; the Lua runtimes described here remain as the way
> mods add them, and mods may also add behaviours, components and
> systems in Lua.

## The roles of Lua

Lua has four roles in Phantom. It describes the game definitions, which
are read only once while a game loads. It runs mission scripts and the
computer opponent during play, inside the simulation, so both of them
must be deterministic. Later it may also run scripts for the interface,
which do not need to be deterministic because they only affect what the
player sees.

## Deterministic mode

We keep the Lua source code in the repository, which allows us to add a
deterministic mode to the Lua states that run inside the simulation. In
this mode, any attempt to create a floating-point number raises an
error, whether it comes from a literal such as `1.5` or from the `/`
operator. Scripts use integer division with `//` instead, together with
a fixed-point type that the engine provides, and they take random
numbers only from the engine's deterministic generator. As a result,
someone who makes a mod cannot break replays or multiplayer, not even by
accident.

## The mission interface

Mission scripts react to events. The engine tells a script when the
mission starts, when an interval has passed, when a timer runs out, when
a unit is destroyed, when a unit enters an area and when a building is
finished.

A script can ask for information, such as the units inside an area, the
resources and buildings of a player or the details of a cell. It can
also act: it can create units and give them orders, reveal parts of the
map, show messages, play voices and videos, update the objectives, and
declare that a player has won or lost.

A script keeps its whole state in a table called `mission.state`, which
the engine provides and writes into saved games.

## The sandbox

Scripts cannot access files or the operating system, and they can only
load other scripts from their own package. Their memory use is limited,
and every tick gives them a budget of instructions, so a script that
runs into an endless loop cannot freeze the game.

## Mods

A mod is a package with the `.phm` extension. Its manifest gives the
name and version of the mod, the mods it depends on and its place in the
loading order. (Built later as `engineSdk.md` describes: the manifest is
`mod.lua`, a package may also be a plain folder, and the load order is
the order in which the player gives the mods.) A mod can change game definitions and add assets and
scripts. The active mods are part of the hash of the game definitions,
so saved games, replays and multiplayer matches require the same mods.

## Versioning

The Lua interface has a version number, and its documentation is
generated from the code. Older mods keep working as the interface grows.

## The computer opponent

The computer opponent is written in Lua, so people who make mods can
write new opponents. Supreme Commander and the Spring engine work the
same way. The heavy work, such as route queries and threat maps, is done
by helper functions written in C that the opponent calls. The opponent
makes its decisions every few ticks, which leaves Lua fast enough for
the task.

## Consequences

The changes to Lua have to be carried over whenever we update Lua. The C
helpers for the opponent belong to the stable interface, so they have to
be designed with care.
