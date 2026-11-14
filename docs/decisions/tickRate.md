# Simulation tick rate

## Context

Strategy games run their simulation at very different rates. According
to statements from their developers and to community sources, Stormgate
runs at 64 ticks per second, games on the Spring engine such as Beyond
All Reason run at 30, StarCraft II runs at 22.4 and Supreme Commander
runs at 10.

In a lockstep game a command takes effect a few ticks after the player
gives it, so a shorter tick makes the game feel more responsive. The
price is processor time, because every unit is simulated on every tick.
Network traffic hardly depends on the tick rate, since only the players'
commands travel over the network.

## Decision

The engine does not fix the tick rate. Each game sets its own rate in
its definitions, and the default is 30 ticks per second. Speeds, ranges
and durations are written per second in the definitions, and the engine
converts them into ticks while it loads them.

The length of a tick never changes during a match. The game speed
setting only changes how many ticks run in one real second, and the
renderer interpolates between ticks at the refresh rate of the display.
