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
