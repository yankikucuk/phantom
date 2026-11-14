# Game definitions in Lua

## Decision

Game definitions describe units, buildings, weapons and the technology
tree, and they are written as Lua tables. This way someone who makes a
mod works in a single language for both data and scripts. A definition
can build on another one, so a heavy tank can be written as an ordinary
tank with stronger armour.

The engine reads the definitions only once, while a game is being
loaded, and it does so in a sandboxed Lua state. It converts every
number into a fixed-point value and copies the result into C
structures. During play the simulation never asks Lua for a definition,
which keeps the game both deterministic and fast.

Maps and saved games have their own formats, which are described in a
separate decision.

## How a definition builds on another

The owner later settled how inheritance works. A unit or building with
`base = "name"` starts as a copy of the definition of that name in the
same list and overrides what it gives itself. Tables of named fields,
such as `weapon`, `movement` or a cost, are merged field by field, so a
heavy tank can give only `weapon = { damage = 40 }`; lists, such as
`producedBy` or `requires`, replace the base's list whole, so a
definition can also take a producer away. A definition marked
`abstract = true` is a template: others build on it, but it is no unit or
building of the game. A base may itself have a base. A missing base, a
unit based on a building or the other way round, and bases that lead
back to the definition itself are refused with a message that says so.

The engine resolves the inheritance once, in the sandboxed Lua state,
after every definition file has run and before the C structures are
filled, so the rest of the engine only ever sees whole definitions. The
merge gives the same result in any order, so it is deterministic, and
the hash of the definitions covers the resolved values: the proving
ground's vehicles, rewritten on an abstract `vehicle` template, kept
exactly the hash they had.
