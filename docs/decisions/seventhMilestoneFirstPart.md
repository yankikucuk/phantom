# Decisions of the first part of the seventh milestone

## Context

The seventh milestone brings multiplayer games. The simulation has been
deterministic since the first milestone, with fixed-point numbers, its
own random numbers and a fixed order of commands, so that lockstep
multiplayer could follow; replays, saved games and the computer
opponents already prove that the same commands give the same world on
every run. The owner decided how the first part is built.

## Decision

### Lockstep

Every machine runs the whole simulation, and only the players' commands
travel. Ticks are grouped into turns of three ticks, a tenth of a second
at thirty ticks a second. The commands a player gives during one turn
take effect two turns later, which hides the time they take to reach
everyone; the first two turns therefore carry no player's commands. A
tick runs only once its turn has arrived, so a slow machine or a slow
network holds everyone at the same tick, and the picture waits at the
last tick rather than guessing. Replays follow, because the match records
the commands it takes as before.

`src/network/netLockstep.c` is the client's side: the interface puts the
local player's orders into the lockstep's outbox instead of the match's
queue, the outbox goes out at the start of every turn, stamped for the
turn two ahead, and the relay's whole turns wait until the match reaches
them. `src/strategy/multiplayer/multiplayerGame.c` steps a match through it.

### The relay

One player hosts a relay, `src/network/netServer.c`, which the host's own
client reaches over the loopback address. The relay owns no game state:
it waits for the commands of every human slot for a turn, which may be
none, marks every command as its sender's own so no player can order
another's units, sorts them by player and sequence, and sends the whole
turn to everyone. The same code can later run as a dedicated server.

### Transport

ENet 1.3.18 is vendored, a small C library under the MIT licence that
carries messages over UDP reliably and in order. `src/network/netTransport.c`
wraps it, and for tests it can lose a share of the datagrams it receives,
which ENet then sends again, and hold every message back for a delay.
`src/network/netProtocol.c` writes the messages: the greeting, the lobby,
readiness, the start with the seed, each player's commands for a turn,
the whole turns, the state hashes, the disagreement and the replacement
of a player who left.

### Versions

Every machine must run the same engine with the same definitions on the
same map, or the worlds drift apart. The owner therefore asked for a check
when a player connects. The greeting carries the protocol's version, the
engine's version with the commit it was built from, such as
`0.1.0 (6fc1378)`, and the hash of the game's definitions; the relay
refuses a player whose version or definitions differ from the host's and
says why. The commit is read when CMake configures the build. The lobby
carries the hash of the host's map, every machine checks its own copy of
the map the lobby names, and a player whose copy differs cannot be ready;
the lobby says so. The relay accepts readiness only with the host's map,
so a changed client cannot slip past.

### Hashes

After the last tick of every turn each machine sends its state hash, and
the relay compares them. When they differ it tells everyone, and each
machine saves its state as a saved game named after the turn and the
player, for comparing. The state saved is the one at the moment the
message arrives, a few turns after the turn that differed; keeping the
states of recent turns is left for later.

### The lobby

The host starts a game with `--host port` and the others join with
`--join host:port`; `--name` gives the player's name. The window shows
the lobby over the map: every slot with its player or computer opponent
and whether they are ready, a Ready button, and for the host a button
that cycles each slot no human holds through open, the computer at easy,
normal and hard, and closed, and the Start button, which works once
every human is ready. Open slots are closed when the game starts. There
is no matchmaking and no way through routers yet; the host's port must be
reachable.

### Computer opponents

Computer opponents run on every machine, as they do in a game alone,
because their scripts are deterministic; their orders never travel.

### Players who leave

When a player leaves, the relay stops waiting for them and names the
next turn it will hand out; every machine lets a computer opponent, the
standard script at normal difficulty, take over the slot from that turn,
so all of them add it before the same tick. The owner left open whether
the game pauses first; it does not, because a player who left cannot come
back until joining a running game exists, so there would be nothing to
wait for. The pause belongs with that later part. The owner added a rule for it: a
machine whose state disagreed with the others may never join that game
again.

### Headless games and tests

Headless, `--autopilot script[:difficulty]` lets a computer opponent play
the local player, its orders travelling through the network like a
human's, and the host starts the game as soon as no slot is open. The
run prints its tick and state hash, which must be the same on every
machine. Three tests prove the parts: `netLockstepTest` checks the
messages and the lockstep by hand, `netGameTest` plays a relay and two
clients in one process over a network that loses a tenth of its datagrams
and delays every message, catches a change made to one machine as a
disagreement, and plays on after a player leaves, and `headlessMultiplayer`
plays two processes of the engine against each other.

## Postponed

- Saving multiplayer games and joining a running game, with the pause
  for a player who left.
- Keeping the states of recent turns, so a disagreement can be dumped at
  the turn where it began. (Done in the ninth milestone, E4.)
- Matchmaking, finding games on the local network, and ways through
  routers. (Games on the local network came in the ninth milestone, E1;
  matchmaking and ways through routers are still open.)
- Chat between the players. (Done in the ninth milestone, E2.)
- Adjusting the input delay to the measured latency. (Done in the ninth
  milestone, E3.)
