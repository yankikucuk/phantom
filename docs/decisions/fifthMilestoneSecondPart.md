# Decisions of the second part of the fifth milestone

## Context

The second part of the fifth milestone adds audio and cinematic video. The
owner split it in two, audio first, and decided how the audio works on
top of `audio.md`. The simulation only reports what happens, and the audio
decides what to play from sound names written in Lua, so sound can never
change the game. FLAC and WAV masters play directly during development,
and a packaging tool turns them into Opus for released games, encoding only
the files that changed. Missions can play sounds and choose their music.
The test sounds and a short loop of music are synthesized by a script, so
they raise no licence questions. libopus, libogg, opusfile, libopusenc and
the FLAC and WAV decoders of dr_libs are vendored. The volumes live in a
`settings.lua` in the player's folder, which the first start writes with
defaults. Units answer when they are selected, moved and sent to attack.
Any number of sounds may play, but at most 32 are heard, chosen by
priority and distance, and the same sound starting again at once in the
same place is merged. Sounds are panned in stereo and fade with distance,
and the mixer keeps every sound's place, so more speakers can follow with
the three-dimensional camera.

This document records the choices that the audio needed, its measurements
and the parts left for later. The video will be added to it when it is
built.

## Decision

### Libraries

libopus 1.6.1, libogg 1.3.6, opusfile 0.12, libopusenc 0.3, dr_flac
0.13.4 and dr_wav 0.14.6 are vendored as `vendor/README.md` records, with
checksums from their publishers. Each is built by a small build file of
Phantom's own. libopus is built in portable C, in floating point, without
its neural-network parts and its hand-written SIMD code: Phantom decodes
short sounds once while loading and encodes only in the packaging tool, so
the portable code is fast enough, and the trained weights of those parts
would have added 22 megabytes to the repository.

### Events, not sounds

The simulation reports three new events beside the removed entities and
finished buildings that missions already used: a shot, a unit that left
its factory and a building that waits to be placed. The world publishes
the events of every tick in its snapshot, and the program hands each
snapshot to the audio after the tick, so the audio hears every tick, not
only the ones that are drawn. Missions ignore the new events. Nothing in
the simulation reads them, and the state hash does not change.

### What plays what

A game names its sounds in `audio.lua`, beside `game.lua`. The table
`types` gives each entity type its sounds for `fire`, `death`, `select`,
`move` and `attack`; the table `game` gives the game's own sounds,
`buildingPlaced`, `buildingReady`, `unitReady`, `click` and `cannot`; and
`music` lists the pieces of music by name. A sound is a path inside the
game folder or a list of up to four paths, which play in turn. A name that
the engine does not know, an entity type that the definitions lack and a
path that leaves the game folder are refused while loading, so a misspelt
name cannot silence a sound unnoticed. The file only changes what the
player hears, so it stays out of the definitions hash, like the fonts. A
game without it runs silently.

Shots, deaths and placed buildings are heard where they happen. A sold
building makes no sound. The announcements of a finished unit and of a
building ready to place are voices without a place, and only the local
player hears its own. The answers of units are voices too. The interface
knows nothing of sound: it notes cues, a click on the sidebar, a refusal,
and the answer of the first selected unit when a selection is made or an
order given, and the program hands them to the audio. A group therefore
answers with one voice.

Priorities decide what is heard when more than 32 sounds play: voices and
the interface first, then deaths, then shots, of which a battle has the
most; within a priority, the loudest at the listener wins. The sounds that
are not heard go on silently and are heard again from the right moment
when the crowd thins. A sound that starts again within 60 milliseconds and
three cells of itself is not started twice, which keeps a volley of rifles
a volley. More than 1024 sounds at once make the one nearest to its end
give way.

The listener stands in the middle of the view and hears fully what lies
within half the view's width; beyond, sounds fade out over twice that
distance. The pan keeps the power of a sound the same as it crosses the
view. All of this is in `src/audio/mixer.c`, which knows nothing of the
game; `src/audio/gameAudio.c` connects it to the events, the cues and the
definitions.

### Mixing on the main thread

The mixer runs on the main thread after every frame and keeps about sixty
milliseconds of sound queued in an SDL audio stream, in blocks of ten
milliseconds. No audio thread ever reads the game's data, so nothing needs
a lock. A frame that takes longer than the queue lasts would let the sound
stutter; the main loop already limits how long a frame may catch up, and
the queue can grow if that proves too short on slower machines.

Effects and voices are decoded once while the game loads, at 48 kHz in
floating point; a file at another rate is resampled by linear
interpolation, which is fine for effects, but masters should be delivered
at 48 kHz. Music is streamed and repeats; streamed music must be at 48 kHz
already. A sound file that a mission names is decoded the first time it
plays and kept.

### Settings

`settings.lua` in the player's folder holds the volumes of the master,
music, effects, voices and interface as whole percents. It is Lua like
every data file of the engine and is read in the loading sandbox; a
missing value keeps its default, and a malformed file is reported and the
defaults are used. There is no menu yet, so the file is the way to change
them.

### Missions

`mission.playSound(path, x, y)` plays a file of the game folder at a cell
or, without a cell, everywhere, and `mission.playMusic(name)` chooses a
piece of the game's music. Neither reaches the simulation: the sounds of a
tick wait in the mission's status for the audio, and the name of the music
is part of the status. The test mission plays a warning when the raids
start and a call when the reinforcements arrive.

The music belongs to the mission's saved section, so a loaded mission plays
the music it played. The section moved to its second version for that, and
a first-version section is still read, with the game's first piece as its
music. This is the first upgrade of a saved section, the path that
`fileFormats.md` decided for every later change.

### Packaging

`phantomPack sounds [--game folder]` finds every FLAC and WAV master below
the game folder, except in `packed/`, and encodes it into an Ogg Opus file
at the same path below `packed/`, mono at 64 and stereo at 128 kilobits
per second. `packed/sounds.txt` keeps the checksum of every master, and a
master whose checksum and Opus file are unchanged is skipped. The engine
plays a master while it exists and its Opus file otherwise, so a release
copies the game without its masters. The Opus files are made again from
the masters for every release, so `packed/` stays out of the repository.

### Test sounds

`tools/audio/makeTestSounds.py` synthesizes the eighteen test sounds and a
loop of 24 seconds of music from sine waves, noise and envelopes with the
standard library of Python, from a fixed seed, and writes them as FLAC
masters with the `flac` program into `games/proving/assets`. Real sounds
replace them later.

## Measurements

These figures were measured on the development Mac with the default
preset; other machines will differ.

| Measurement | Result |
|---|---|
| Mixing the scripted battle of the test map, with music | 0.42 ms per second of sound |
| Sounds playing at once in that battle | at most 6 |
| FLAC masters of the test game | 1.6 MB, of which the music is 1.1 MB |
| The same packed as Opus | 496 KB |
| Packing all of them | 0.5 seconds; a second run encodes nothing |
| State hash of the test mission after 3000 ticks, before and after its sounds | unchanged |

## Consequences

The games of the engine now have sound. These parts were left for later:

- More than two speakers, which wait for the three-dimensional camera.
- A menu for the volumes and a way to choose the music.
- Fading and crossfading between pieces of music, and music that changes
  with the battle.
- Voices that are decoded only when needed; every sound of the test game is
  small enough to decode while loading.
- Resampling better than linear interpolation for masters that are not at
  48 kHz.
- The SIMD code of libopus, if encoding or the sound of videos ever needs
  it.
