# Input and commands

## Decision

Only commands change the simulation. Input from the mouse and the
keyboard goes to the interface layer, the interface layer turns it into
commands, the commands wait in a queue for the tick on which they take
effect, and the simulation carries them out.

### The interface layer

The interface layer belongs to the local player. It holds the selection,
the control groups, the camera, the pointer modes and the menus. It may
use floating-point numbers, and it never changes the simulation
directly. Saved games store its state in their interface section.

### Commands

A command is a small piece of data. It records what kind of command it
is, which player gave it, which entities it applies to and what its
target is, which can be either a position or an entity. It also carries
flags, for example whether the command is added to a queue with the
Shift key or whether the units attack anything they meet on the way, and
a sequence number. Commands have a single binary form, which is used on
the network and in replays alike.

### One path for every player

The local player, players on the network, replays and the computer
opponent all produce the same commands. This also means that the
opponent can be prevented from reading parts of the map that it cannot
see. Mission scripts are the only exception, because they run inside the
simulation.

### Commands take effect on a later tick

In a game for one player, a command takes effect on the next tick. In a
multiplayer game, it takes effect as many ticks later as the network
requires. The path is the same in both cases, and only the delay
differs. Commands that take effect on the same tick are applied in order
of player number and then sequence number, on every machine.

### The simulation checks every command

For every command, the simulation checks whether the player owns the
entities, whether the handles are still valid and whether the command is
allowed for those entities. Invalid commands are ignored. This protects
the game against cheating and against handles to entities that no
longer exist.

### Immediate feedback

The interface shows the target marker and plays the unit's reply at the
moment the player clicks, so the game never feels slow, even though the
simulation acts one tick later.

### The command set

The engine provides commands for moving, attacking, moving while
attacking, stopping, guarding and patrolling, as well as for queuing
waypoints. It also provides commands for producing units, building and
placing structures, cancelling, selling, repairing, setting a rally
point, deploying, and loading or unloading units.

In addition, a single generic command uses an ability, which it
identifies by number. Abilities that belong to a particular game, such
as harvesting, are defined in the data and in Lua, so they do not need
new engine commands.

### Key bindings

Keys are bound to actions, such as "stop the selected units", rather
than to fixed functions. The bindings are kept separately for the map,
the sidebar and the menus, they are stored in the settings file, and the
player can change them.
