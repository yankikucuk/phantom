# Audio

## Formats

Every sound is delivered as a lossless FLAC file. These files are the
masters, and they are kept so that the sounds can be edited again later.

When a game is packaged for release, the engine's packaging tool
converts the masters into Opus files at 48 kHz, and it only converts
files that have changed since the last run. The Opus files are read with
the opusfile library on top of libopus, which the engine already uses
for video. A released game therefore contains only Opus files, which are
about four to six times smaller than FLAC while sounding the same to the
listener.

During development the engine can also play FLAC and WAV files
directly. A new sound can therefore be tried in the game at once,
without packaging, and the same is true for people who make mods.

## Loading

Sound effects are decoded once while the game loads and are kept in
memory, so they play without any delay. Voices that are heard often are
kept in memory as well, and the remaining voices are decoded when they
are needed. Music is streamed while it plays.

## Mixing

The mixer works at 48 kHz with floating-point numbers. Audio lies
outside the simulation, so floating point is allowed here.

The number of sounds that can play at the same time is not limited.
When many sounds play at once, their priorities decide which ones the
player hears.

Each sound is placed according to its position in the world, in stereo
or in surround. The same code will serve a three-dimensional camera
later.

Music, sound effects, voices and the interface each have their own
volume setting.

The simulation only reports events such as "this entity made this
sound". The audio layer decides how to play them, so sound never affects
determinism.

## Alternatives we rejected

Releasing the FLAC files would keep the sound lossless, but the game
would become four to six times larger. WAV files are far larger still.
Ogg Vorbis is the older generation of Opus and sounds worse, and MP3
falls behind Opus in both quality and size.
