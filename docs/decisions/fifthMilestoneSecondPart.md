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

The owner then decided how the cinematic video is built on top of
`cinematicVideo.md`. dav1d and nestegg are vendored beside the libopus that
the audio brought; nestegg reads the WebM container, dav1d the AV1
pictures and libopus the sound. The graphics card turns the decoded planes
into colours with a shader, and the pictures serve both full-screen
cut-scenes and videos in panels inside the game. The sound goes through the
mixer, and the pictures follow the sound's clock. dav1d is built in
portable C first, and its assembly follows only if a measurement shows that
1080p does not play in real time. The test video is a camera tour of the
test models rendered in Blender and encoded by ffmpeg, with the
synthesized music, as a 1080p and a small file. A cut-scene holds the
simulation, so the number of ticks and therefore replays are untouched,
and Escape or Space skips it; panel videos do not hold the game.
Subtitles are SRT files per language beside a video, chosen by the
language in `settings.lua` with English as the fallback. `--video` plays a
file, and missions start cut-scenes and panel videos. A cut-scene allows no
quick save, and panel videos are not saved.

This document records the choices that the audio and the video needed,
their measurements and the parts left for later.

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
view. All of this is in `src/engine/sound/mixer.c`, which knows nothing of the
game; `src/strategy/audio/gameAudio.c` connects it to the events, the cues and the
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

### Video libraries

dav1d 1.5.4 and nestegg are vendored as `vendor/README.md` records. dav1d
is built from the upstream sources by a build file of Phantom's own, which
reads the source lists from the upstream `meson.build` and compiles the
templates for 8-bit pictures; a configuration header of Phantom's own
replaces the one that meson generates, with every architecture switch off.
nestegg has no releases, so it is pinned to a commit.

### Decoding

`src/engine/video/videoDecoder.c` reads the WebM file as it plays, so a long video
never sits in memory. nestegg hands out the packets in the file's order:
picture packets wait in a queue until dav1d wants them, and sound packets
are decoded by libopus at once into a buffer of stereo frames at 48 kHz,
after the pre-skip that the Opus header names. Asking for a picture may
read sound and asking for sound may read pictures, and nothing is lost
either way. At the end of the file dav1d gives out the pictures that it
still holds when it is asked again without new data. dav1d uses one thread
for each core, which stay inside dav1d. The engine plays 8-bit 4:2:0
pictures, which is what every encoder writes by default, and refuses
others.

### Pictures on the graphics card

A video keeps three single-channel textures, brightness at full size and
the two colour differences at half, and each new picture is copied into an
upload buffer that cycles, so the card can still read the last picture
while the next is written. `shaders/video.hlsl` turns the three samples into
a colour with the BT.709 matrix in the limited range that encoders write.
The video is a quad of the sprite batch with a draw of its own, so it takes
its place in the order of the frame: a cut-scene's black background goes
below it and its subtitle above. A test draws a decoded picture offscreen
and compares five pixels with the same conversion done on the processor.

### Playing

`src/engine/video/videoPlayer.c` plays a video. Its sound reaches the mixer as a
stream that the mixer pulls from while it mixes, and the frames that the
mixer has taken, less the sixty milliseconds of the sound card's queue, are
the clock. The picture whose time the clock has reached is uploaded, and a
video that fell behind uploads the pictures it skipped in one frame,
because a picture's planes last only until the next is decoded. A video
without sound, or played without a sound card, follows the time of the
frames. The stream plays at the master volume alone, because a video
brings its own mix; a cut-scene hushes the game's music while it plays,
and a panel video does not.

### Cut-scenes and panel videos

A cut-scene covers the window: black, the picture as large as fits without
changing its shape, and the subtitle centred over a dark band near the
bottom. While it plays, no tick runs and no time is saved up, so the game
continues exactly where it stopped; the interface shows only the
cut-scene, notes Escape or Space as a request to skip, and ignores F5 and
F9. A panel video shows in a frame at the top right of the map area with
its subtitle below, while the game goes on.

`mission.playVideo(name)` and `mission.showVideoPanel(name)` play
`videos/name.webm` of the game folder, whose name may only hold letters and
digits. Like the mission's sounds, the requests wait in the mission's
status for the program and never reach the simulation, and saved games do
not keep them. The test mission shows the test video in a panel when it
starts. `phantom --video file.webm` plays a cut-scene before the game,
and a headless run decodes it and reports its pictures and length.

### Subtitles

`src/engine/video/subtitles.c` reads SRT files: numbered blocks of a time range
and lines of UTF-8 text, which are joined with spaces, because the
interface wraps them to its own width. A malformed time range is refused
with its line. A video `name.webm` takes `name.<language>.srt`, with the
language of `settings.lua`, or `name.en.srt` when there is none in it. The
test video has English and Turkish subtitles.

### Test video

`tools/video/makeTestVideo.sh` renders 540 frames of
`tools/video/renderTestVideo.py` in Blender with EEVEE, a camera that
circles the outpost while two red tanks drive in, and encodes them with the
test music with SVT-AV1 and libopus into `games/proving/videos/tour.webm`
at 1920 by 1080 and `tourSmall.webm` at 480 by 270, which the tests decode
quickly.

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
| The same with the mission's panel video | unchanged |
| Decoding the 1080p test video with dav1d in portable C | 540 pictures in 0.47 s, about 1160 per second |
| The test videos | 940 KB at 1080p and 450 KB at 480 by 270, each 18 seconds |
| Rendering and encoding the test videos | about five minutes |

## Consequences

The games of the engine now have sound and cinematic video. The test video
is simple to decode, flat colours that hardly move, so real cut-scenes will
decode far more slowly than the figure above; with forty times real time to
spare, the portable build is kept, and the assembly of dav1d waits for a
measurement with real videos. These parts were left for later:

- More than two speakers, which wait for the three-dimensional camera.
  (Done in the tenth milestone for quad, 5.1 and 7.1, panned by the place
  on the screen; `tenthMilestoneAudio.md`.)
- A menu for the volumes and a way to choose the music. (The volumes are
  on the settings screen since the ninth milestone, A1; choosing the music
  is still open.)
- Fading and crossfading between pieces of music, and music that changes
  with the battle. (Crossfades came in the ninth milestone, F3, and music
  that follows the battle in the tenth.)
- Voices that are decoded only when needed; every sound of the test game is
  small enough to decode while loading.
- Resampling better than linear interpolation for masters that are not at
  48 kHz. (Done in the tenth milestone for sounds; music must still be at
  48 kHz.)
- The SIMD code of libopus, if encoding or the sound of videos ever needs
  it. (Done in the tenth milestone.)
- The assembly of dav1d and 10-bit pictures, once real videos need them.
  (Done in the tenth milestone; `tenthMilestoneVideo.md`.)
- Transparent videos, which cinematicVideo.md leaves to VP9 with alpha if
  they are ever needed. (Done in the tenth milestone, in AV1.)
- A volume of its own for the sound of videos, which now follows the
  master volume alone. (Done in the tenth milestone.)
- Seeking and pausing videos, an intro before the menus, and missions that
  wait for a cut-scene to end before they go on. (Done in the tenth
  milestone.)
