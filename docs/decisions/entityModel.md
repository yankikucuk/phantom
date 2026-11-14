# Entity model

## Context

Phantom has to serve strategy games in general, so the abilities of
units and buildings must combine freely. A building that can fire, for
example, should not need any new engine code. The order in which
entities are processed has to be deterministic, and saving and replaying
a game should stay simple.

We considered three approaches. Separate object pools for every kind of
object are simple, but a general engine built that way ends up copying
code between the kinds. The flecs library is mature and written in C,
but it is a large dependency whose internal tables are reorganised when
components change, so the processing order and the layout of saved games
would depend on its internals. We chose the third approach, which is a
small entity component system of our own.

## Decision

An entity is identified by a 32-bit handle that combines an index with a
generation counter, so a handle to an entity that no longer exists is
detected.

The data that every tick reads is stored in tightly packed arrays. This
covers the position, the facing, the owner, the definition and the
health of each entity.

Abilities are expressed as components. The first set of components
covers movement, weapons, turrets, harvesting, production, cargo,
buildings, sight and flight. Each Lua definition lists the components it
uses, so a building that fires is simply a building with a weapon and a
turret.

Systems are plain C functions that run once per tick in a fixed order.
That order is kept in a single table and runs from commands through
movement, collision, combat, damage, economy, production and sight to
the final clean-up. Each system visits entities in the order of their
index.

Removing an entity is deferred. When an entity dies during a tick, it is
only marked, and all marked entities are removed together at the end of
the tick. As a result, no array changes while a system is still working
on it.

Work may later be spread over several processor cores, for example for
route finding and sight. When that happens, the partial results are
always merged in a fixed order so that the outcome stays deterministic.

## Consequences

We write the queries and the debugging tools ourselves. Lua scripts can
only reach entities through their handles.
