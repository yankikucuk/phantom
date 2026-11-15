# Decisions of the second part of the seventh milestone

## Context

The first part made multiplayer games play in lockstep through a relay on
the host's machine, with a computer opponent taking over from a player who
left. The owner decided how the second part saves such games, resumes
them, waits for a player whose connection is lost, and lets players join
a game that is already running.

## Decision

### Saving

When the host presses F5, the relay asks every machine to save the game
before the first tick of the next turn it will hand out. Every machine
holds the same world, so each writes an identical saved game, which gets a
section of its own, `MULT`, with the lobby and the slot that machine
played. Other players' F5 says that only the host saves. A saved game
holds the state before that turn; the commands that were already on their
way for the next two turns are not in it, so a resumed game starts with
two turns without orders, as a new game does.

### Resuming

`phantom --host port --load file.phs` hosts the saved game. The lobby has
its slots as they were saved: computer slots stay the computer's, and each
human slot waits for the player of the name it was saved with, while a
player of another name takes the first free slot. When the game starts,
the host sends the saved game to every player, so the players need no
copy of their own; every machine loads it and the lockstep carries on from
the turn it was saved before. The saved game must fit in one message,
which ENet allows up to 32 MB.

### Waiting for a player

When a player's connection is lost, the relay keeps waiting for the
player's commands, so the game stops for everyone, tells them, and waits
thirty seconds; the relay also notices a machine that stops answering
within ten seconds. When the player does not come back in time, a computer
opponent takes the slot, as in the first part; the relay's lobby then
names the slot the computer's, so a game saved later resumes it so.

### Joining a running game

A player may join a running game into the slot of a player who is being
waited for, under the same name, or into a slot that the computer took
over. The relay asks one of the playing machines for the game as it stands
before the first tick of the next turn it will hand out, sends it to the
joiner with every turn handed out since, and lets the joiner catch up,
which it does as fast as it can while the others play on, or wait for it
when it is the player they wait for. Once the joiner has caught up, the
relay names a turn from which the slot is the joiner's again: the first
turn the slot still owes commands for, or, when the computer played it,
the turn after the next one handed out. Every machine learns of that turn
before it comes, stops the computer opponent there, and the joiner's
orders count from it on. Only one player joins at a time. As the owner
ruled, a game whose machines have once disagreed cannot be joined at all.

### Tests

`netJoinTest` plays all of it inside one process over the loopback network
with a little loss and delay: a player who drops out and comes back under
the same name, a newcomer who takes a slot back from the computer, a save
that gives the same world on both machines, a resumed game whose players
take their saved slots, and a refused joiner after a disagreement. The
machines' states are compared after each part.

### Leftovers closed later

The owner later put the leftovers of this part in the queue, and they were
closed as follows.

- **Taken-over slots across a save.** The saved section MULT reached its
  second version, which stores, between the local player's slot and the
  lobby, the slots the computer had taken over from players who left: a
  slot left more often than it was handed back. A resumed relay marks
  those slots as taken over again, so a newcomer may join them once the
  game runs, exactly as during the saved game. Saved games of the first
  version read with none taken over.
- **Choosing a slot.** A player in the lobby may move to any open slot
  with the new message `NET_CHOOSE_SLOT`, which the lobby offers as a Sit
  here button on every open slot. The relay moves the player, who is no
  longer ready, opens the old slot, which keeps any name it waits for, and
  welcomes the player to the new slot. In a resumed game this lets a
  player of another name take the slot saved for someone else.
- **Separate processes.** `tests/headlessJoinResume.sh` plays with separate
  processes of the engine: a guest's process ends, a new one joins under
  the guest's name, receives the running game and plays on to the host's
  hash; then the host resumes the game it saved at tick 300 and a guest of
  the saved name ends with it alike. Headless runs gained `--save-at tick`
  and `--save file.phs` for this, and they say when they joined a running
  game or went on from a saved one, which the script checks.
- `netJoinTest` now also has a player of another name sit in a saved slot
  and a latecomer join a slot the computer took over before the save.

### A detail of ENet

Sending a saved game splits it into fragments, and ENet marks fragments
by shifting an `int` into its sign bit, which UndefinedBehaviorSanitizer
stops at. The vendored copy stays unchanged; only that check is left out
of ENet in the sanitizing builds.

## Postponed

- None of the earlier leftovers; see Leftovers closed later.
