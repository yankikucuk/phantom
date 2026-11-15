# The tenth milestone: audio

## Context

The fifth milestone gave the games sound and left four parts for later:
music that changes with the battle, resampling better than linear
interpolation for masters that are not at 48 kHz, the SIMD code of
libopus, and more than two speakers. The owner decided that all four are
built now. The music follows the battle as a game's `audio.lua`
describes it, switching with the crossfade of the ninth milestone (F3)
and with hysteresis, while a mission's `playMusic` still takes
precedence; there is no picker for the player. The resampler is chosen
by measurement, libopus's intrinsics are turned on with the run-time
detection that upstream needs, and the mixer renders the device's own
layout, panning by the place of a sound on the screen. The criterion of
`ninthMilestone.md` places each part: the mixer, the resampler and the
device belong to the engine's core, since every game with sound needs
them and they name nothing of the genre; the battle that the music
follows is the toolkit's. A separate volume for the sound of videos is
another track's work and is left out here.

## 1. Music that follows the battle

| Part | Layer | Where |
|---|---|---|
| `battleMusic` in `audio.lua`: the measure and the levels | Toolkit | `strategy/data/audioDefinitions.c` |
| Measuring the battle from the snapshot, the levels and their hysteresis | Toolkit | `strategy/audio/battleMusic.c` |
| Changing the music, the precedence of missions | Toolkit | `strategy/audio/gameAudio.c` |
| The battle loop of the test game | Test game | `tools/audio/makeTestSounds.py`, `tests/game/data/assets/music/provingBattle.flac` |

`audio.lua` may hold a table `battleMusic`. Its `levels` go from the
calmest to the fiercest, two to four of them, and each lists the pieces
of `music` that it plays in turn, one more each time the level starts.
The battle is measured in points: every one of the local player's
entities that loses health on a tick adds `attacked` (2 by default), and
every shot, landing and death that the player hears within `near` cells
(12) of its forces adds `combat` (1); the player's own count at once, and
another's only when the player hears it, which under the fog of war means
seeing it. The sum halves every `halfLife` seconds (8), turned into a
share kept per tick when the file loads, so the measure follows game
time and the game's speed.

Every level after the calmest starts at once when the measure reaches its
`enter`, since battles break out suddenly, and gives way to a calmer
level only after the measure has stayed below its `leave` (half of
`enter` unless given, never above it) for `linger` seconds (15). The
music then falls to the fiercest level that the measure still reaches.
The gap between `enter` and `leave` and the linger are the hysteresis: a
battle that flares and dies down keeps its music, and a short lull does
not bring the calm back. A level is entered with the same two-second
crossfade as a mission's music. The loader refuses a level that names a
piece `music` lacks, a calmest level with bounds, levels whose `enter`
does not rise, and a `leave` above `enter`, each with its place.

Health is compared with the snapshot of the tick before, as the
interface does for the minimap's attack signals (`ninthMilestone.md`,
C5), but per entity and every tick: the signals stay quiet for ten
seconds within twelve cells, which suits an alarm and would measure a
long battle as a single attack. A gap between ticks, as after loading,
counts no lost health.

A mission that calls `playMusic` holds the music from then on; the
battle goes on being measured, but no longer changes the piece. Saved
games already keep the mission's music, and the application plays it
on the first tick after loading, so a loaded mission sounds as before.
The measure itself is not saved: it is the audio's, outside the
simulation, and a loaded game starts calm and measures again. A game
without `battleMusic` starts with its first piece, as before, so every
existing `audio.lua` stays valid; the file is data outside the
definitions hash, and the Lua interface version, which covers scripts,
is unchanged.

The test game has a second loop of 8 seconds at 120 beats per minute,
synthesized by the same script from the same seed after the calm loop,
which therefore comes out byte for byte as before. In its scripted battle
the measure reaches 40, the test game's `enter`, on tick 262 and peaks
near 140.

Alternatives: counting the attack signals of the interface would have
reused C5 but measures a battle by its first shot; following the battle
on screen, near the camera, would change the music as the player looks
around rather than as the player is fought; levels chosen by the measure
alone, without the gap and the linger, would change the music every time
a battle hovered around a bound, which the test's flares reproduce.

Tests: `battleMusicTest` checks the fading of the measure over its
half-life, the entry on the very tick the measure reaches it, six flares
below the leave each shorter than the linger without a change, a stretch
between the bounds without a change, the fall on the last tick of the
linger, a jump over a level and a fall over two, the pieces in turn, and
what the observation counts and leaves out, with and without fog.
`gameAudioTest` plays the scripted battle and requires the battle music
with its crossfade, and requires a second audio whose mission chose the
calm piece to keep it; it also checks the refusals. Making the battle
change the music despite the mission's choice fails `gameAudioTest`, and
dropping the linger fails `battleMusicTest`.

Limits: a level's piece repeats until the level changes, since the
music streams loop without telling where they end; the measure has no
notion of the size of a battle beyond counting; and music must still be
at 48 kHz.

## 2. Resampling

| Part | Layer | Where |
|---|---|---|
| Bringing decoded masters to 48 kHz | Engine | `engine/sound/resampler.c`, used by `engine/sound/sound.c` |
| The Speex resampler as a library of its own | Vendored | `vendor/opusenc/CMakeLists.txt` (`speexResampler`) |

Sounds that are not at 48 kHz are resampled while they load by the Speex
resampler at quality 10: a Kaiser-windowed sinc of 256 taps, from a
polyphase table, whose cutoff lies just below the lower of the two
Nyquist frequencies. The filter's delay is skipped at the start and its
tail flushed at the end, so a sound keeps its place in time and its
length of `frames × 48000 / rate`. The packaging tool decodes masters
through the same function, so a released Opus file made from a 44.1 kHz
master now carries the windowed sinc's result instead of linear
interpolation's.

Four ways were measured with `tests/resamplerTest.c` and a study program
on sines: THD+N is the power of everything that is not the sine after
fitting its amplitude and phase; for a sine above 24 kHz, the level that
folds back into the output.

| Case | Linear | SDL3 stream | Speex 5 | Speex 8 | Speex 10 |
|---|---|---|---|---|---|
| 44.1 kHz master, 1 kHz sine | −62 dB | −86 dB | −112 dB | −123 dB | −135 dB |
| 44.1 kHz, 10 kHz | −20 dB | −80 dB | −110 dB | −120 dB | −135 dB |
| 44.1 kHz, 18 kHz | −6 dB | −19 dB | −115 dB | −114 dB | −134 dB |
| 22.05 kHz, 8 kHz | −9 dB | −31 dB | −116 dB | −130 dB | −131 dB |
| 96 kHz, 30 kHz sine, folded back | 0 dB | 0 dB | −138 dB | −139 dB | −153 dB |
| 88.2 kHz, 40 kHz sine, folded back | −5 dB | −2 dB | −118 dB | −119 dB | −136 dB |
| Time for 10 s of stereo at 44.1 kHz | 1 ms | 2 ms | 10 to 100 ms | 16 to 56 ms | 65 to 280 ms |

The times varied with the load of the machine, on which other builds
ran. SDL3's `SDL_AudioStream` (`vendor/sdl/src/audio/SDL_audioresample.c`)
uses a bandlimited interpolation of 12 taps after Julius Smith's method,
with an 80 dB Kaiser window, but keeps its cutoff at the input's Nyquist
frequency whatever the direction: brought down from 96 kHz, a 30 kHz tone
passes whole and folds to 18 kHz, and near the top of a 44.1 kHz master
its images come back at −19 dB. It would also have put SDL into the sound
library, which stays free of SDL so the packaging tool runs without a
window. A windowed sinc of Phantom's own would have repeated the Speex
resampler, which libopusenc already carries for the same task, bringing
input to 48 kHz for Opus; libsamplerate would have been a new download of
the same quality class. Quality 10 was chosen over 5, libopusenc's own
setting, because the cost is paid once, at load or packaging, and only for
masters that are not at 48 kHz, while the result ships.

The resampler's copy is unchanged; it is built once as `speexResampler`,
with libopusenc's symbol prefix, and both libopusenc and the engine link
it, so the packaging tool holds one copy.

Tests: `resamplerTest` requires THD+N below −110 dB and the error against
the exact sine below −80 dB for 44.1, 22.05 and 96 kHz masters, folded
tones from 96 and 88.2 kHz below −110 dB, the length, and stereo kept
apart; it measures linear interpolation beside it. Quality 3 fails it, and
so does leaving the filter's delay in. `audioTest`'s WAV at 24 kHz is now
read in its middle, past the ringing that a sinc filter shows at a sound's
sudden start.

Limits: music still has to be at 48 kHz, since the streams are not
resampled; the same resampler could serve them in streaming form later.

## 3. libopus SIMD

| Part | Layer | Where |
|---|---|---|
| NEON, SSE to AVX2 and the run-time detection of libopus | Vendored | `vendor/opus/CMakeLists.txt`, `vendor/opus/celt/{x86,arm}`, `vendor/opus/silk/{x86,arm,float/x86}` |

The build follows the definitions that upstream's meson build writes for
Clang. On 64-bit ARM the NEON intrinsics are presumed, since every such
processor has them, and no run-time detection is needed. On x86-64, SSE
and SSE2 are presumed, as every such processor has them, while the SSE4.1
and AVX2 files are compiled with their own flags and called only after
libopus's cpuid check (`OPUS_HAVE_RTCD`, `CPU_INFO_BY_C`) has found the
instructions; this covers the Windows cross build. A universal Mac build
keeps the portable code, and `-D PHANTOM_OPUS_INTRINSICS=OFF` builds it
alone for measuring.

The decoder was checked with the RFC 8251 test vectors through
upstream's `opus_demo` and `opus_compare`, the tool by which libopus
states its tolerance: all twelve pass in mono and stereo, with and
without SIMD, natively on arm64 and on x86-64 under Rosetta 2, with the
same quality figures. The float output differs from the portable build's
by at most 1.5e-7, 145 dB or more below the signal. Decoding the 320
seconds of the vectors runs at 1326 times real time without and 1329
with SIMD on arm64, and at 1052 and 1056 on x86-64 under Rosetta;
encoding 20 seconds of stereo at 128 kbit/s rose from 252 to 279 times
real time on arm64 and from 194 to 227 under Rosetta. Decoding does not
gain, since the compiler already vectorizes the portable decoder and the
intrinsics serve mostly the encoder's analysis. `vendor/README.md`
records the files, the checksum of the vectors and the figures.

Limits: Rosetta 2 offers SSE4.1 but not AVX2 here, so the AVX2 files were
built and linked but not run; a real x86-64 machine with AVX2, such as the
owner's Windows machine, would run them.

## 4. More than two speakers

| Part | Layer | Where |
|---|---|---|
| Layouts, panning in two dimensions, rendering N channels | Engine | `engine/sound/mixer.c` |
| The channels of the default device | Engine | `engine/platform/audioOutput.c` |
| The ground direction of a screen direction | Engine | `engine/render/camera.c` (`cameraScreenOffsetToWorld`) |
| The listener of the view and the device's layout | Toolkit | `strategy/application/application.c`, `strategy/audio/gameAudio.c` |

The audio asks SDL for the channels of the default playback device and
the mixer renders the nearest layout of SDL's orders: stereo for one to
three channels, quad for four or five, 5.1 for six or seven and 7.1 for
eight or more; SDL fits the stream to the device. The listener stands in
the middle of the view facing up the screen, so a sound up the screen,
away from the viewer, reaches the front speakers and one down the screen
the rear ones. Its direction is panned between the two speakers around it
with a constant-power curve; a sound near the middle of the view spreads
evenly over all of them and gathers toward its neighbours as it moves out
to the view's side, the powers blended so their sum stays one. The fade
by distance is unchanged. The speakers stand at ±45° and ±135° in quad;
at 0°, ±30° and ±110° in 5.1, after ITU-R BS.775; and in 7.1 the side pair
at ±90° and the back pair at ±150°, inside the ranges that Dolby and THX
recommend. The low-frequency channel carries no placed sound, leaving bass
to the device's own management. Music, the sound of videos and sounds
without a place play on the front pair, as in stereo; a placed stereo
sound feeds its left channel to the speakers on the left, its right to
those on the right and both to the centre.

Stereo keeps its pan across the view and ignores up and down, as before.
The listener now carries the world directions of right and of up on the
screen, which the application takes from the camera, so in the isometric
view, which turns the ground by 45°, a sound to the right on the screen is
panned right; before, the pan used the world's x axis in both views. A
listener without directions hears as the front view shows the world.

Tests: `audioTest` checks, for each layout and 64 directions at nine
distances, that the powers add up to the square of the fade and that the
low-frequency channel stays silent; the speakers that sounds ahead,
right, left and behind reach in quad, 5.1 and 7.1, with their gains; a
turned listener; and a 5.1 render with a placed sound in the centre, a
voice on the front pair and music on the front pair alone. Panning with
front and rear swapped fails it.

Limits: the layout is chosen when the game's audio starts, so a device
that changes its layout while a game runs is converted by SDL rather than
mixed anew; height channels and 3D panning wait for the three-dimensional
camera; the vertical reach is the horizontal one, so sounds at the top
edge of a wide view lie between the middle and the front.

## Sources

- SDL 3.4.20, `vendor/sdl/src/audio/SDL_audioresample.c` and the channel
  layouts in `vendor/sdl/include/SDL3/SDL_audio.h`.
- Julius O. Smith, Digital Audio Resampling,
  <https://ccrma.stanford.edu/~jos/resample/>, which both SDL's and the
  Speex resampler cite.
- The Speex resampler in libopusenc 0.3, `vendor/opusenc/src/resample.c`.
- libopus 1.6.1, <https://downloads.xiph.org/releases/opus/opus-1.6.1.tar.gz>:
  `CMakeLists.txt`, `meson.build`, `celt/x86/x86cpu.c`.
- The RFC 8251 test vectors,
  <https://opus-codec.org/static/testvectors/opus_testvectors-rfc8251.tar.gz>.
- Speaker placement after ITU-R BS.775, Dolby and THX, as summarized at
  <https://acousticfrontiers.com/blogs/articles/home-theater-speaker-layout-5-1-and-7-1-recommendations-from-dolby-thx-and-itu>.
