# Mission, campaign, saved game, replay and mod files

## File extensions

Phantom uses short extensions of three letters for its own files.

| Extension | File |
|---|---|
| `.phx` | A map or a mission |
| `.phc` | A campaign |
| `.phs` | A saved game |
| `.phr` | A replay |
| `.phm` | A mod |

## Maps and missions

A map or a mission is stored as a single file, which is a zip package.
A player only has to handle one file, while someone who makes a mod can
still open the package and look inside.

The package contains a file called `map.lua` with the title, the
players, the starting positions and the rules of the map. It also
records the tick rate if the map uses a different rate from the game's
default. A second file, `terrain.bin`, holds the layers of the terrain
in a compressed binary form, because large maps would be far too big as
text. Its contents are described in the terrain decision. The map of a
mission names it in `map.lua` with `mission = "name"`, and the game's C
code gives the mission of that name (`engineSdk.md`); a mod may instead
bring a script called `mission.lua`, which contains the triggers, the
objectives and the cut-scenes. Skirmish maps have neither. Finally, the folders `briefing` and `assets` hold
the briefing and any pictures or sounds that belong only to this map.

## Campaigns

A campaign is a package of the same kind. It contains the missions, the
order in which they are played and the branches between them.

## Saved games

A saved game is a binary file made of sections, much like a PNG or a
RIFF file. The first section is a header with the format version, the
engine version, a hash of the game definitions, the name of the map, the
date, the play time and a small picture. The list of saved games shows
this information without reading the rest of the file.

The second section holds the simulation, which means every entity
together with its components. The handle design allows this data to be
written directly.

The third section holds the state of the mission. Lua's internal state
cannot be written to a file, so a mission script has to keep its state in
a table that the engine provides, and the engine saves that table. A
mission written in C keeps its state in a block of bytes that the engine
owns and saves as it is; from its third version the section says which
of the two follows, and from its fourth it keeps the cut-scene whose end
the mission still waits for (`docs/decisions/tenthMilestoneVideo.md`).

The fourth section holds the state of the interface, such as the camera
position, the selection and the control groups.

From the second version of the format, every section's bytes are stored
compressed with zlib's deflate, or as they are when that would not make
them smaller; the checksum covers the bytes as they were before, and files
of the first version are still read (ninthMilestone.md, F1).

The engine also writes the commands that wait in the queue for a later
tick and, with the computer opponent, the state of each opponent, each in
a section of its own. The sections are described in
`fifthMilestoneFirstPart.md`. The craters of play follow in the section
`CRAT`, outside the simulation, as `projectiles.md` describes.

Every section has its own version number. When a game saved with an
older version of the engine is loaded, its sections are upgraded, so
old saved games keep working. Autosaves use the same format.

## Replays

Because the simulation is deterministic, a replay only has to record how
the game started and what the players did. It stores the map, the hash
of the game definitions and the random seed, followed by every player's
commands, tick by tick. At regular intervals it also stores a hash of
the simulation state, so a replay that drifts away from the original
game is noticed immediately. The same structure will later be the basis
of multiplayer.

## Mods

A mod is a package with a manifest that gives its name, its version,
the mods it depends on and its place in the loading order. The details
are described in the Lua scripting decision.
