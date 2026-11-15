# The tenth milestone: the video track

## Context

The fifth milestone gave the engine cinematic video (`cinematicVideo.md`,
`fifthMilestoneSecondPart.md`): WebM files with 8-bit AV1 pictures and
Opus sound, decoded by dav1d in portable C, drawn by a shader and heard
through the mixer, as cut-scenes that hold the game and as panel videos
over the map. It left seven things for later, and the owner decided that
the tenth milestone does all of them: an intro before the menus, missions
that wait for a cut-scene to end, pausing and seeking, a volume of its own
for the sound of videos, dav1d's assembly, 10-bit pictures and transparent
videos. Each part is placed by the criterion of the ninth milestone: the
engine's core when any game needs it and it names nothing of the genre,
the strategy toolkit when it is particular to strategy games or works on
the toolkit's systems, the network when it carries what machines
exchange. Nothing of this track touches the network. The sources that
were read are named in each section.

## 1. An intro before the menus

| Part | Layer | Where |
|---|---|---|
| A video over the whole window outside a game, frame by frame, with its own mixer and sound card | Engine | `engine/ui/videoScreen.c` |
| The name of the intro in `game.lua`, kept out of the definitions hash | Toolkit | `strategy/data/definitionsLoader.c`, `strategy/simulation/definitions.h` |
| Playing it once per start before the first menu, and `--no-intro` | Toolkit | `strategy/application/application.c` |

`game.lua` names the intro by `intro = "tour"`, a video of the game's
`videos` folder, found through the content folders, so a mod may replace
it. The name holds letters and digits alone, as the names of a mission's
videos do, and is refused otherwise while the game loads. It only plays,
so it stays out of the definitions hash like the title and the fonts,
which `definitionsTest` checks. The window plays it once at every start,
before the first menu and only when the command line chose nothing to
play, so tools, tests and `--video` keep their way; `--no-intro` leaves it
out, and a game without `intro` goes straight to the menus. The intro
uses the player's master and video volumes, language and keys, which the
front end reads anyway.

Playing a video outside a match needed a screen of its own: the cut-scene
of a match lives in the match's main loop with its renderer, its audio
and its interface. `videoScreen` draws the same cut-scene panel through
the screen renderer of the menus, opens a mixer and the sound card for the
video alone and closes them before the menus open theirs. It is driven
frame by frame (`videoScreenFrame`), as the front end is, so
`videoRenderTest` plays the transparent fixture on an offscreen window,
reads a frame back, pauses it, lets it go on and skips it.

The alternative was to start the front end's audio early and play the
intro inside the front end. The front end has no sound of its own yet, and
the intro is no menu, so a screen that any game can put before its menus
is simpler and stays in the engine.

## 2. Missions that wait for a cut-scene

| Part | Layer | Where |
|---|---|---|
| `mission.onVideoEnded(name)` and the cut-scene that the mission waits for | Toolkit | `strategy/mission/mission.c`, `missionActions.c`, `missionApi.c` |
| The waited cut-scene in the mission's saved section, version 4 | Toolkit | `strategy/mission/missionState.c` |
| The Lua interface, version 3 | Toolkit | `strategy/data/luaInterface.h`, `docs/reference/lua.md` |

The video plays outside the simulation, and its end depends on the clock,
on the player's keys and on whether a window exists at all, so the end
cannot enter the simulation as it happens. Two paths were weighed.

The end could travel as a command through the command queue, the way
orders do: the machine that showed the video would queue "the video
ended" for the next tick, replays would record it, and lockstep would
carry it to the other machines. That makes the end deterministic once it
is recorded, but every machine shows its own copy of the cut-scene and
would end it at a different moment, so one machine's end would have to be
chosen and sent, a command would exist that no player gives, and a
headless run, which shows no video, would never send it, so a mission that
waits would wait for ever there.

The path that was chosen needs no message at all. A cut-scene already
holds the simulation: while it plays no tick runs and no time is saved up
(`fifthMilestoneSecondPart.md`). For the simulation, a cut-scene asked for
on tick T has therefore ended when tick T + 1 comes, whatever happened
outside it: the video played to its end, was skipped, could not be opened
or never played because the run is headless. The mission remembers the
cut-scene it waits for and the tick that asked for it, and the next tick
calls `mission.onVideoEnded(name)` before it handles the world's events,
on every machine and in every replay alike. The handler may ask for the
next cut-scene, whose end the tick after reports; of several cut-scenes
asked for on one tick, the last plays and ends, because the status holds
one. Panel videos do not hold the game and their end depends on the
clock, so they report no end; a mission that waits for one starts a timer
of its length.

A game may be saved between the tick that asks for the cut-scene and the
next, as a headless `--save` at the tick limit or a multiplayer save does,
so the waited cut-scene is part of the mission's saved section, which
moved to its fourth version: after the areas come the name of the
cut-scene, empty for none, and the tick. Sections of the first three
versions are still read, with nothing to wait for. `missionTest` runs a
mission that chains two cut-scenes from its handler and logs the ticks of
their ends, 1 and 2, and loads the game saved at tick 0, which hears of
both ends at the same ticks; with the call to the handler taken out, the
test fails.

The Lua interface moved to version 3 for the new handler; the simulation
track bumps it to 3 too for a function of its own, and both additions
belong to the same version. The C interface of missions
(`phantom/mission.h`) has no handler for the end: a new field in
`PhantomMissionDefinition` would change the size of a structure that
games compiled against the current header pass to the engine, so it waits
for a change of the C interface's version.

## 3. Pausing and seeking

| Part | Layer | Where |
|---|---|---|
| Seeking through the cues, flushing dav1d and libopus | Engine | `engine/video/videoDecoder.c` |
| Pausing, seeking and showing the picture reached | Engine | `engine/video/videoPlayer.c` |
| The keys of a full-screen video | Engine | `engine/video/videoControls.c` |
| The sign of a paused cut-scene | Engine | `engine/ui/videoPanel.c` |
| The keys of a cut-scene in a match | Toolkit | `strategy/interface/interface.c`, `strategy/application/application.c` |

`videoDecoderSeek` asks nestegg for the cue of the video track at or
before the time (`nestegg_track_seek`), which leads to the start of the
cluster of the last key picture; nestegg finds the cues through the
SeekHead wherever the file keeps them, as ffmpeg's WebM files do at their
end. The decoder then drops what belongs to the old place: the picture it
handed out, the queued packets, the data dav1d had not taken and the
decoded sound, and it flushes both dav1d decoders and resets libopus.
Picture packets that hold no key picture are skipped until one does, and
the pictures and the sound before the time are decoded and dropped, so
the seek is exact: the next picture is the first at or after the time,
and the sound starts at it. Opus needs about 80 milliseconds after a
reset to converge; the cluster before the time gives it that and more
whenever the time lies a little after the key picture.

Placing the sound after a seek needed care. WebM keeps the time of an
Opus block before the pre-skip, as Matroska's CodecDelay describes, and
in whole milliseconds, so a block's time misses its frame by up to 24
frames at 48 kHz. Every Opus packet starts on the grid of the shortest
Opus frame, 2.5 milliseconds, counted from the stream's start, so the
decoder puts the block's time on that grid before taking the pre-skip
away. `videoDecoderTest` seeks into the middle of a group of pictures of
the tour and of the 10-bit fixture and compares the picture, by a
checksum of every plane, and a tenth of a second of sound with a decode
from the start to the same time: the pictures are equal and the sound
differs by at most 0 and 0.000018. Taking the block's time as it is made
the sound differ by up to 0.4, which the test caught.

The player pauses by standing still: its clock no longer moves, it shows
the same picture and its stream gives silence without using up the sound,
so the sound goes on from the same frame. A seek sets the clock to the
target and shows the picture there at once, also while paused. Seeking
past the end ends the video. The sixty milliseconds of sound that the
mixer queued for the sound card before a seek are still heard, which the
clock already leaves out as the latency; clearing that queue belongs to
the audio.

In a cut-scene and on the intro, Escape and the skip key end the video, P
pauses it and lets it go on, and the back and forward keys go five
seconds back or ahead. A match passes its skip key and its scrolling keys
left and right, which nothing else needs while the cut-scene covers the
game, so a player who rebinds scrolling rebinds seeking with it. P is no
action of its own: every action is bound, and a bound key goes before the
sidebar's hotkeys during play, so a new action on P would take P from
every game whose units use it. A paused cut-scene shows two bars in its
top left corner. `videoPlayerTest` pauses, seeks forward and back, goes on
and skips with the keys, and checks that a paused stream gives silence
and keeps the sound's clock.

## 4. A volume for the sound of videos

| Part | Layer | Where |
|---|---|---|
| The category `SOUND_VIDEO`, at whose volume a stream plays | Engine | `engine/sound/mixer.c` |
| `volume.video` in `settings.lua` and its row on the settings screen | Engine | `engine/data/settings.c`, `engine/ui/menus.c` |
| Handing the volume to the mixer | Toolkit | `strategy/audio/gameAudio.c` |

A video brings its own mix, so its stream played at the master volume
alone. The mixer now has a category for the sound of videos, and a stream
plays at its volume and the master volume; the music's volume, which a
cut-scene sets to zero to hush the game's music, does not reach it. The
audio track works on the mixer at the same time, so the change to it is
the category and one multiplication. `settings.lua` keeps the volume as
`volume.video`, the settings screen shows it as "Videos", and the intro
takes it too. The settings needed no version: a file without the key
keeps the default of 100, and an older engine reads only the keys it
knows, so files go both ways. `videoPlayerTest` plays a stream at half
the volume of videos and gets half the samples, and `gameAudioTest` reads
an old and a new file.

## 5. dav1d's assembly

| Part | Layer | Where |
|---|---|---|
| The arm64 and x86-64 assembly of dav1d 1.5.4, built on macOS, Linux and Windows | Vendored | `vendor/dav1d/CMakeLists.txt`, `vendor/dav1d/config` |
| Choosing assembly or portable C at run time | Engine | `engine/video/videoDecoder.c` (`videoDecoderUseAssembly`) |

The fifth milestone kept dav1d in portable C until a measurement asked
for more. The owner now decided to build its assembly. The archive of
dav1d 1.5.4 that `vendor/README.md` records was downloaded again, its
SHA-256 checked, and its `src/arm` (without the 32-bit code), `src/x86`
and `src/ext/x86/x86inc.asm` copied unchanged; none of them holds a word
that the repository forbids. The build file reads the C source lists from
upstream's `src/meson.build` as before and lists the assembly files in
that file's order. What meson tests about the assembler,
`vendor/dav1d/CMakeLists.txt` tests the same way: the highest `.arch`
level the arm64 assembler takes and whether it knows the dot-product,
i8mm, SVE and SVE2 instructions, whether Linux has `getauxval`, and for
x86-64 a `config.asm` with the values meson writes, compared with a
meson build of the same archive for the Windows cross target. The arm64
files go through the C compiler, the x86-64 files through nasm, with the
object format of the platform. A Mac build for one architecture follows
`CMAKE_OSX_ARCHITECTURES`, a build for several gets the portable C, and
`-DPHANTOM_DAV1D_ASSEMBLY=OFF` or a missing nasm does the same.

dav1d asks the processor what it supports when a decoder opens, through
`sysctlbyname` on macOS, `getauxval` on Linux and
`IsProcessorFeaturePresent` on Windows for arm64 and `cpuid` for x86-64,
and takes the fastest functions it may use, so one build runs on every
processor of its architecture. Upstream's release builds trim away the
portable functions of what the build guarantees, NEON on arm64 and SSE2 on
x86-64; Phantom keeps them (`TRIM_DSP_FUNCTIONS` 0), so the processor
features can be masked at run time and a test can decode the same video
both ways. The first measurement, with the trimming on, showed no gain at
all, because the mask could not turn NEON off; that is how the setting
was found.

`videoDecoderTest` decodes the tour, the 10-bit and the transparent
fixture with the assembly and in portable C and requires the same
pictures byte for byte. The same check passed in an arm64 Linux
container, in the x86-64 build of macOS under Rosetta (SSE up to 4.2) and
in an x86-64 Linux container under Rosetta (AVX2). The figures below come
from a loop of dav1d alone, the packets in memory, on an Apple M5 Pro
while the other tracks built on the same machine, so they vary by about a
fifth from run to run.

| 1080p video | One thread, assembly | One thread, C | Every core, assembly | Every core, C |
|---|---|---|---|---|
| The tour, flat colours, 8 bits | 820 to 915 per second | 307 | 1790 to 2090 | 850 to 1140 |
| Grain over test bars, 34 Mbit/s, 8 bits | 51 to 55 | 26 to 31 | 109 to 112 | 87 to 101 |
| A zooming fractal, 10 bits | 149 to 161 | 70 to 72 | 267 to 443 | 266 to 320 |
| The tour, x86-64 under Rosetta on macOS | 266 | 147 | 766 | 535 |
| The tour, x86-64 Linux under Rosetta, AVX2 | 207 | 104 | 442 | 293 |

The assembly makes one thread two to three times as fast; with every
core the gain shrinks to between one and two times, because more cores
share the work that the assembly speeds up while the parts that wait for
each other stay, and the grain video, at a bit rate far above a
cut-scene's, gains least. Every case plays 1080p in real time with room to spare.
The grain and fractal videos were made for the measurement with ffmpeg's
lavfi and are not kept. AVX-512 and a real x86-64 processor were not at
hand, so those functions were built and linked but not run, and the
Windows build was compiled and linked but not run.

## 6. 10-bit pictures

| Part | Layer | Where |
|---|---|---|
| dav1d's templates for 16 bits | Vendored | `vendor/dav1d/CMakeLists.txt` |
| The bit depth and range from the sequence header, samples of two bytes | Engine | `engine/video/videoDecoder.c` |
| Textures of 16 bits and the levels of the shader | Engine | `engine/platform/graphics.c`, `shaders/video.hlsl` |
| The fixture and how it is made | Tooling | `tools/video/makeFormatTestVideos.sh`, `tests/fixtures/videos/deepColor.webm` |

dav1d builds its templates for 16 bits beside those for 8, which serve 10
and 12 bits. The decoder learns the bit depth and the range from the
sequence header in the track's `av1C`, or from the first picture packet,
which starts with one, so the graphics card is prepared before the first
picture; it plays 4:2:0 at 8, 10 and 12 bits and refuses other layouts,
as before.

Three ways to draw the pictures were weighed. Converting them to 8 bits
on the processor, with dithering, would keep the shader as it was but
throw away what the video was made with and cost a pass over every
sample, three megabytes per 1080p picture. Shifting the samples to the top
of sixteen bits on the processor would let the shader read them as they
come but cost the same pass. Phantom uploads dav1d's planes as they are
into `R16_UNORM` textures, the value in the low bits, and gives the
shader a uniform of levels: the factor from a sampled value back to its
code value, and black, white and the middle of the colour differences in
that bit depth's codes, limited or full range. The shader is the same for
8 and for 10 bits; only the levels differ. The upload doubles, which the
graphics card hardly notices, and SDL's GPU interface is asked whether it
samples the format before a video is created. SDL's GPU textures have no
planar formats such as P010, so the planes stay three textures.

`tools/video/makeFormatTestVideos.sh` draws the fixture straight in
`yuv420p10le` with ffmpeg's `geq`: brightness rising across the picture
from code 64 to 940, which 8 bits cannot hold, colour differences moving
with time, and a tone of 440 Hz, encoded by SVT-AV1 with a key picture
every second. `videoDecoderTest` finds samples that are no multiple of
four and a brightest code above 900, and `videoRenderTest` draws a
picture and compares four pixels with the conversion done on the
processor from the 10-bit codes.

The pictures stay in the BT.709 matrix of high-definition video, which is
what SDR video uses at either depth. HDR video, with the BT.2020 matrix
and the PQ or HLG transfer, would need a matrix and a tone mapping of its
own, and stays open.

## 7. Transparent videos

| Part | Layer | Where |
|---|---|---|
| The opacity from BlockAdditional 1, decoded by a second dav1d | Engine | `engine/video/videoDecoder.c` |
| The opacity plane and premultiplied output | Engine | `engine/platform/graphics.c`, `shaders/video.hlsl` |
| Panel videos without a frame | Engine | `engine/ui/videoPanel.c` |
| The muxer and the fixture | Tooling | `tools/video/muxAlphaWebm.py`, `tools/video/makeFormatTestVideos.sh`, `tests/fixtures/videos/transparent.webm` |

WebM carries the alpha of VP8 and VP9 as Matroska describes: the video
track sets `AlphaMode` to 1, and every picture is a BlockGroup whose
BlockAdditions hold a BlockMore with the BlockAddID 1 and, as its
BlockAdditional, the picture of the opacity, encoded by the same codec as
a second stream whose brightness plane is the opacity. Chrome, Firefox,
ffmpeg's libvpx and GStreamer follow it. For AV1 no such mapping exists:
the codec mappings of Matroska name the alpha only for VP8 and VP9, the
AV1 mapping does not mention BlockAdditions beyond saying that they are
not needed, no encoder writes an opacity for AV1 into WebM, and the AV1
decoders of browsers and of ffmpeg read none. AV1 itself carries an
opacity only in AVIF images, as an auxiliary image of the HEIF file,
which has no counterpart in WebM.

The alternatives that remained were these:

- VP9 with alpha for transparent videos alone, as `cinematicVideo.md`
  foresaw. It is the one convention that players and encoders support,
  but it needs a second video decoder, libvpx, vendored and kept beside
  dav1d, for a few videos.
- The opacity packed beside or below the colour in one picture of double
  size, as some engines do. Every encoder and player handles it, but the
  file looks broken in any other player, the picture costs twice the
  pixels, the encoder blurs the seam, and nothing in the file says that
  it is packed.
- Two files played in step. Two demuxers would have to stay in step
  through seeks and late frames, and a video would be two files.
- The VP8 and VP9 convention applied to AV1: `AlphaMode` 1 and
  BlockAdditional 1 holding an AV1 temporal unit of the opacity.

Phantom takes the last. It is the convention that Matroska defines for
the alpha of a codec, with the codec of the track, so it needs no second
decoder library, keeps one file, seeks with the colour, and a player that
does not know it shows the colour as an opaque video, since players skip
BlockAdditions they do not read. The opacity stream is a 4:2:0 AV1 stream
of the same size and bit depth, or a monochrome one, whose brightness is
the opacity and whose sequence header says whether its range is full or
limited; SVT-AV1 takes no monochrome input, so the fixture encodes the
opacity as brightness with neutral colour differences. The colour and the
opacity must have their key pictures at the same pictures, so the encoder
must not place key pictures by scene changes; the muxer checks it.

nestegg reads the track's `AlphaMode` and hands out a packet's
BlockAdditional by its id (`nestegg_packet_additional_data`). The decoder
opens a second dav1d for the opacity with one picture in flight, so each
packet gives its opacity at once, and matches the opacities to the
pictures by their times; a picture whose opacity is missing keeps the
last one. The graphics card gets the opacity as a fourth texture, at full
size for a transparent video and of one sample for an opaque one, which
the shader ignores; the shader multiplies the colour by the opacity, as
the sprites are premultiplied, so a transparent video blends over the map
or over another panel. A transparent panel video draws no frame behind
it. A cut-scene still lies on black, where a transparent video shows as
black around its shape.

`tools/video/muxAlphaWebm.py` writes such files from two WebM files that
ffmpeg encoded with the same settings, the colour with its sound and the
opacity alone: it keeps the colour's header, information and tracks, adds
`AlphaMode` and `MaxBlockAdditionID` to the video track, turns the video's
SimpleBlocks into BlockGroups with the opacity of the same time and a
ReferenceBlock for predicted pictures, copies every other block, and
writes a SeekHead and Cues for the key pictures. The fixture is test bars
with a disc of opacity that moves over a clear background, two seconds
at 320 by 180. `videoDecoderTest` finds an opacity for every picture, full
in the disc and none in the corner, and the same opacities after a seek;
`videoRenderTest` draws the picture over the map and requires each pixel
to be the video's colour over the map's, mixed by the opacity, inside the
disc, on its soft edge and in the clear corner. With the opacity's
decoding taken out, the decoder's test fails.

## Versions

- The Lua interface moved from 2 to 3 for `mission.onVideoEnded`.
- The mission's saved section moved from 3 to 4 for the cut-scene that a
  mission waits for; the saved game's own format, the world state, the
  replay and the network protocol are unchanged.
- The settings carry no version and needed none.

## Limits

- Panel videos report no end to the mission.
- The C interface of missions has no handler for the end of a cut-scene.
- HDR video is not drawn as such; 10-bit pictures use the BT.709 matrix.
- Transparent AV1 in WebM is Phantom's convention, which other players
  show as opaque video.
- The sound queued for the sound card before a seek is still heard.
- AVX-512, a real x86-64 processor and the Windows build were not run.
