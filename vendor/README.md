# Vendored libraries

This folder holds copies of the third-party libraries that Phantom builds
from source. They are copied into the repository rather than added as
submodules, so that every platform builds exactly the same code and no
system packages are needed. Each library keeps its upstream file names
and its own licence.

## SDL 3.4.20

SDL provides the window, input, timing and the GPU interface. It is
built as a static library by `vendor/sdl/CMakeLists.txt`, which is the
upstream build script.

| Item | Value |
|---|---|
| Version | 3.4.20 (`release-3.4.20-0-gf00dc919c`) |
| Source | <https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz> |
| SHA-256 | `f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f` |
| Licence | zlib licence, see `sdl/LICENSE.txt` |

The checksum matches the digest that GitHub publishes for the release
asset. The archive's detached signature (`SDL3-3.4.20.tar.gz.sig`) was
also checked, and it is a good signature from Sam Lantinga's keys
`1528635D8053A57F77D1E08630A59377A7763BE6` and
`0900104363B4C9D4223DE149D913FE7D4B61D39B`.

Only the parts that the build needs were copied: `CMakeLists.txt`,
`cmake`, `include`, `src`, `wayland-protocols`, `LICENSE.txt`,
`README.md` and `REVISION.txt`. The tests, the examples, the
documentation, the IDE projects, the Android project and the release
scripts were left out, and so was `cmake/test`, which only serves the
left-out tests.

Two further changes were made to the copy so that it follows the
project's vocabulary rules:

- The OpenVR video driver in `src/video/openvr` was removed. It is
  disabled by default (`SDL_OPENVR` is off), Phantom does not use it, and
  one of its generated headers contained a word that the project does not
  allow.
- In the change history inside `src/stdlib/SDL_malloc.c`, the e-mail
  address of a contributor was removed for the same reason. The name of
  the contributor is kept.

When SDL is updated, the same parts are copied again and these two
changes are repeated.

## Lua 5.5.1

Lua runs the game definitions, the mission scripts, the computer
opponents and the behaviours of mods. It is built as a static library by
`vendor/lua/CMakeLists.txt`, which belongs to Phantom because Lua itself
ships only a Makefile.

| Item | Value |
|---|---|
| Version | 5.5.1, the newest 5.5 release on lua.org |
| Source | <https://www.lua.org/ftp/lua-5.5.1.tar.gz> |
| SHA-256 | `1c4b4068d67061f2a2231ad2b5422e77acea1487ea9890f6320af614f4373dce` |
| Licence | MIT licence, printed at the end of `lua/src/lua.h` |

The checksum matches the one listed for the archive on
<https://www.lua.org/ftp/>. The folder holds the upstream `src` folder
and `README`. The stand-alone interpreter (`lua.c`) and the compiler
(`luac.c`) are kept in the copy, but they are not built.

### The deterministic-mode patch

Phantom adds a deterministic mode to Lua, as decided in
`docs/decisions/luaScripting.md`. It is controlled by one flag per Lua
state, which the host sets with `luaSetDeterministic(state, 1)`. While the
flag is on, every attempt to create a floating-point number raises a Lua
error, while integer arithmetic and integer division with `//` keep
working. The flag is off in a new state, so unpatched behaviour is the
default.

Every change is marked with the comment `PHANTOM PATCH (deterministic
mode)`, so `grep -rn "PHANTOM PATCH" vendor/lua` lists all of them. The
patch touches these places:

| File | Change |
|---|---|
| `lstate.h`, `lstate.c` | The flag `deterministic` in `global_State`, cleared when a state is created. |
| `lua.h`, `lapi.c` | The public function `luaSetDeterministic`. |
| `ldebug.h`, `ldebug.c` | `luaRejectFloat`, which raises the error, and the macro `luaCheckFloat`. |
| `llex.c` | Float literals such as `1.5`, `1e3` and integers too large for 64 bits are rejected while the chunk is compiled. |
| `lcode.c` | `/` and `^` on constants are not folded at compile time, so the error is raised at run time with a line number. |
| `lvm.c` | Every instruction that would produce a float raises the error: `/`, `^`, arithmetic on an existing float, unary minus on a float and a `for` loop with float values. |
| `lobject.c` | Float results of `lua_arith`, which also serves string arithmetic such as `"3" / 1`. |
| `lapi.c` | `lua_pushnumber`, which covers every library function that returns a float, such as `math.sqrt` and `math.random()`, and `lua_stringtonumber`, which covers `tonumber("1.5")` and `"1.5" + 1`. |
| `lundump.c` | Float constants in precompiled chunks. |

The host has to observe three rules for a deterministic state:

- The libraries are opened before the flag is set, because opening the
  math library creates `math.pi` and `math.huge`. Those two values stay
  readable afterwards, but any arithmetic on them raises the error. The
  script host in `src/engine/script` removes them from the states that
  run in the simulation.
- The state is created with `lua_newstate` and a fixed hash seed instead
  of `luaL_newstate`, which picks a random seed and would make the order
  of `pairs` differ between runs.
- `math.random` keeps its own randomly seeded generator, so the script
  host removes it, together with `math.randomseed`, from every state.
  Scripts take their random numbers from the engine's generator instead,
  through `mission.random`, `opponent.random` and `world.random`.

The test `tests/luaDeterministicTest.c` checks that integer code still
runs, that each kind of float creation listed above is rejected, that the
error names the right line, and that the mode is off by default.

When Lua is updated, the new sources are copied over the old ones and
every marked change is applied again.

## stb_truetype 1.28

stb_truetype reads TrueType fonts and rasterises their glyphs, which the
renderer packs into a glyph atlas for the interface's text. It is a single
header, so `vendor/stb/CMakeLists.txt` and `vendor/stb/truetype.c`, which
belong to Phantom, build it as a small static library that compiles the
implementation once.

| Item | Value |
|---|---|
| Version | 1.28, as the header names itself |
| Source | <https://github.com/nothings/stb>, commit `9f755b604db3492df2cbeb39bf84b81e3e3932e3` of 12 November 2026, the newest commit that changed `stb_truetype.h` |
| File | `stb_truetype.h`, downloaded from `https://raw.githubusercontent.com/nothings/stb/9f755b604db3492df2cbeb39bf84b81e3e3932e3/stb_truetype.h` |
| SHA-256 of the header | `428cfe93520f2aed5e413a220b0db5bba5b17e2ebe5a64e4a8efa9eeeb67ec5f` |
| Licence | MIT licence or public domain, at the user's choice, see `stb/LICENSE` |

The copy holds the upstream header unchanged and the repository's
`LICENSE`, whose SHA-256 is
`eb36e45c704dd0b59730115523e089b051852625b4db0a6fe76c991900af20e7`.

The header warns that it does not check the offsets inside a font file,
so a malicious font could make it read outside the file. Phantom only
loads the fonts that a game folder ships, which are trusted in the same
way as its scripts. A game that accepted fonts from untrusted sources
would need a checked font reader first.

When stb_truetype is updated, the header and the licence are copied
again, and the table above is updated.

### stb_rect_pack 1.02

stb_rect_pack is compiled into the same library by `vendor/stb/truetype.c`.
With it, stb_truetype packs the glyph atlas with a skyline packer instead
of its plain row packer, and the fonts can pack the glyphs of shaped
texts, which they name by glyph number, into the same atlas.

| Item | Value |
|---|---|
| Version | 1.02, as the header names itself |
| File | `stb_rect_pack.h`, downloaded from `https://raw.githubusercontent.com/nothings/stb/9f755b604db3492df2cbeb39bf84b81e3e3932e3/stb_rect_pack.h`, the same commit as `stb_truetype.h` |
| SHA-256 of the header | `cc13ffb3eee8b07b82274a16481007ee1f8c852203a89ab41a3ab8a4a9e32db9` |
| Licence | MIT licence or public domain, at the user's choice, see `stb/LICENSE` |

The header is unchanged.

## libopus 1.6.1, libogg 1.3.6, opusfile 0.12 and libopusenc 0.3

These four libraries of the Xiph.Org Foundation play and write the Opus
sound of released games, as `docs/decisions/audio.md` decides, and libopus
also decodes the sound of cinematic videos. libopus decodes and
encodes Opus, libogg reads the pages of Ogg files, opusfile decodes whole
Ogg Opus files on top of both, and libopusenc writes them for the packaging
tool. Each is built as a static library by a small build file of Phantom's
own in its folder, without the upstream build systems.

| Library | Source | SHA-256 of the archive | Licence |
|---|---|---|---|
| libopus 1.6.1 | <https://downloads.xiph.org/releases/opus/opus-1.6.1.tar.gz> | `6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1` | BSD, see `opus/COPYING` |
| libogg 1.3.6 | <https://downloads.xiph.org/releases/ogg/libogg-1.3.6.tar.gz> | `83e6704730683d004d20e21b8f7f55dcb3383cdf84c0daedf30bde175f774638` | BSD, see `ogg/COPYING` |
| opusfile 0.12 | <https://downloads.xiph.org/releases/opus/opusfile-0.12.tar.gz> | `118d8601c12dd6a44f52423e68ca9083cc9f2bfe72da7a8c1acb22a80ae3550b` | BSD, see `opusfile/COPYING` |
| libopusenc 0.3 | <https://downloads.xiph.org/releases/opus/libopusenc-0.3.tar.gz> | `f616d3aff9b2034547894ccb8ab56c36cf1a4acb0d922c5d7119f97bbe58642c` | BSD, see `opusenc/COPYING` |

The checksums of libopus, libogg and opusfile match the `SHA256SUMS`
files that Xiph.Org publishes beside the archives. libopusenc 0.3 is not
yet listed there, and its checksum matches the one that
<https://opus-codec.org/downloads/> gives for it.

Only the parts that the build needs were copied:

- libopus: `include`, the C files and headers of `src`, `celt` and `silk`
  with `silk/float`, the headers of `dnn`, the source lists
  `opus_sources.mk`, `celt_sources.mk` and `silk_sources.mk`, which the
  build file reads, `package_version` and the licence, authors and readme.
  The demos and comparison programs of `src` and `celt` were removed. The
  SIMD intrinsics were added in the tenth milestone from the same archive:
  `celt/x86`, `silk/x86` and `silk/float/x86` whole, and of `celt/arm` and
  `silk/arm` the NEON intrinsics files with the headers that they and the
  core include. The fixed-point code, the ARM assembly, Ne10 and the ARM
  run-time detection (64-bit ARM always has NEON), the MIPS code, the
  tests, the documentation and the neural-network parts of `dnn` with
  their trained weights, 22 megabytes, were left out; the core includes the
  headers of `dnn` even when those parts are off, so they are kept.
- libogg: `src` and the headers `ogg.h` and `os_types.h`. The generated
  `include/ogg/config_types.h` is written by Phantom from `stdint.h`.
- opusfile: `include/opusfile.h` and `src` without `http.c` and
  `wincerts.c`, which read from the network.
- libopusenc: `include/opusenc.h` and `src`. Its copy of the Speex
  resampler (`src/resample.c`, BSD) is built as a library of its own,
  `speexResampler`, which libopusenc links and the engine's sound uses to
  bring masters that are not at 48 kHz to the mixer's rate
  (`docs/decisions/tenthMilestoneAudio.md`).

The build defines what the upstream configure steps would write into
`config.h` for a floating-point build; the build files list them. No source
file was changed.

When these libraries are updated, the same parts are copied again, the
table is updated and the definitions are compared with the new
`configure.ac` files.

### SIMD in libopus

`opus/CMakeLists.txt` builds the intrinsics of the target processor with
the definitions that the upstream meson build writes for Clang: on 64-bit
ARM the NEON files, presumed present; on x86-64 the SSE and SSE2 files,
presumed present, and the SSE4.1 and AVX2 files, compiled with their own
flags and called only after libopus's cpuid check has found the
instructions (`OPUS_HAVE_RTCD`, `CPU_INFO_BY_C`), which covers the Windows
build. A universal Mac build of several architectures keeps the portable
code, and `-D PHANTOM_OPUS_INTRINSICS=OFF` builds the portable code alone.

The decoder was checked with the official test vectors of RFC 6716 as
updated by RFC 8251
(<https://opus-codec.org/static/testvectors/opus_testvectors-rfc8251.tar.gz>,
SHA-256 `6b26a22f9ba87b2b836906a9bb7afec5f8e54d49553b1200382520ee6fedfa55`),
decoded by the upstream `opus_demo` and judged by the upstream
`opus_compare`, the tool by which libopus states its own tolerance. All
twelve vectors pass in mono and stereo with and without the SIMD code, on
arm64 natively and on x86-64 under Rosetta 2 (which offers SSE4.1, so the
AVX2 files were built but not run), with the same quality figures to the
tenth of a percent. The float output differs from the portable build's by
at most 1.5e-7, about one unit in the last place, and lies 145 dB or more
below the signal.

| Measurement (development Mac, best round of several) | Portable | SIMD |
|---|---|---|
| Decoding the 320 s of the vectors, arm64 | 1326x real time | 1329x real time |
| The same, x86-64 under Rosetta 2 | 1052x real time | 1056x real time |
| Encoding 20 s of stereo at 128 kbit/s, arm64 | 252x real time | 279x real time |
| The same, x86-64 under Rosetta 2 | 194x real time | 227x real time |

Decoding does not change: the compiler already vectorizes the portable
loops of the decoder, and libopus's intrinsics mostly serve the encoder's
analysis, which the packaging tool runs about a tenth to a sixth faster.

## dr_flac 0.13.4 and dr_wav 0.14.6

dr_flac and dr_wav from David Reid's dr_libs decode FLAC and WAV files,
which the engine plays directly during development, as
`docs/decisions/audio.md` decides. Each is a single header, and
`vendor/dr/CMakeLists.txt` and `vendor/dr/audioDecoders.c`, which belong to
Phantom, compile both implementations once into a small static library.

| Item | Value |
|---|---|
| dr_flac | 0.13.4, tag `flac-0.13.4`, commit `806ee9ada8ca9827b22f76827f739c290f37ba48` of <https://github.com/mackron/dr_libs> |
| SHA-256 of `dr_flac.h` | `b8078eeb5d523502eb7964508cd7ec8450bc79d383bec90aa17fd9e2fefd9c24` |
| dr_wav | 0.14.6, tag `wav-0.14.6`, commit `35b5c392cc15456736c440a68dbe073178bbffe0` |
| SHA-256 of `dr_wav.h` | `fad60f1e360d6de726efc1b9a7985610c89c551719e3f110e8b992f0e1f308cd` |
| Licence | public domain or MIT No Attribution, at the user's choice, see `dr/LICENSE` |

The headers were downloaded from
`https://raw.githubusercontent.com/mackron/dr_libs/<tag>/<header>` and are
unchanged. The licence is the repository's `LICENSE` at the dr_flac commit,
whose SHA-256 is
`dd1c647e6f767f8ff4b2dfae0fed314726600a01e0cf1ef556afddd5fa96ff15`.

When dr_libs is updated, the headers and the licence are copied again from
the newest tags, and the table is updated.

## dav1d 1.5.4

dav1d, the AV1 decoder of VideoLAN, decodes the pictures of cinematic
videos, as `docs/decisions/cinematicVideo.md` decides. It is built as a
static library by `vendor/dav1d/CMakeLists.txt`, which belongs to Phantom
and reads the source lists from the upstream `src/meson.build`.

| Item | Value |
|---|---|
| Version | 1.5.4 |
| Source | <https://downloads.videolan.org/pub/videolan/dav1d/1.5.4/dav1d-1.5.4.tar.xz> |
| SHA-256 | `686616b7c69eb88d44459391ab25cac13b6647a3b288835c5784e71c1514a5c5` |
| Licence | BSD 2-clause, see `dav1d/COPYING` |

The checksum matches the `.sha256` file that VideoLAN publishes beside the
archive, and the archive's detached signature is a good signature from the
"VideoLAN Release Signing Key (2018)",
`65F7C6B4206BD057A7EB73787180713BE58D1ADC`. The key has expired, which
does not change that it made the signature; it was checked in a temporary
keyring.

Only the parts that the build needs were copied: `COPYING`, `README.md`,
`THANKS.md`, the headers in `include/common` and `include/dav1d`, the GCC
`stdatomic.h` of `include/compat`, the C files and headers at the top of
`src`, `src/win32/thread.c`, which stands in for POSIX threads on Windows,
and `src/meson.build`, which the build reads. Since the tenth milestone the
assembly of the two architectures that Phantom ships for is copied too,
unchanged from the same archive: the C files, headers and `asm.S` at the
top of `src/arm` with the arm64 assembly of `src/arm/64`, and everything
in `src/x86` with `src/ext/x86/x86inc.asm`. The 32-bit ARM assembly, the
other architectures, the tools, the tests, the examples and the
documentation were left out.

dav1d decodes 8-bit and high-bit-depth pictures: the files whose names end
in `_tmpl.c` are compiled once with `BITDEPTH=8` and once with
`BITDEPTH=16`, which serves 10 and 12 bits. `vendor/dav1d/config/config.h`
and `config/vcs_version.h`, which belong to Phantom, take the place of the
headers that meson generates. What depends on the architecture and the
assembler is tested by `vendor/dav1d/CMakeLists.txt` as the upstream
`meson.build` tests it, and written into `dav1dAssembly.h` and, for x86-64,
`config.asm` in the build folder. `TRIM_DSP_FUNCTIONS` is off, unlike an
upstream release build, so the portable functions stay in the library and
the processor features can be masked at run time
(`videoDecoderUseAssembly`).

The assembly is built for arm64 with the C compiler and for x86-64 with
nasm 2.14 or newer, on macOS, Linux and the Windows cross build;
`-DPHANTOM_DAV1D_ASSEMBLY=OFF` builds the portable C alone, as does an
x86-64 build without nasm and a Mac build for several architectures at
once. dav1d chooses its functions when a decoder opens, from what the
processor reports: `sysctlbyname` on macOS, `getauxval` on Linux and
`IsProcessorFeaturePresent` on Windows for arm64, and `cpuid` for x86-64,
so one program uses NEON, dot products and SVE, or SSE, AVX2 and AVX-512,
where the processor has them. The objects that nasm writes for macOS carry
no platform load command, which the linker notes and which upstream's
builds share.

`videoDecoderTest` decodes every test video with the assembly and in
portable C and requires the same pictures byte for byte. These figures were
measured with a decoding loop of dav1d alone (packets in memory) on an
Apple M5 Pro, while other builds shared the machine, so they vary by about
a fifth from run to run; `docs/decisions/tenthMilestoneVideo.md` has the
whole table:

| Video, 1080p | One thread: assembly / C | Every core: assembly / C |
|---|---|---|
| The test tour, flat colours, 8 bits | about 2.9 times | about 2 times |
| Grain over test bars, 34 Mbit/s, 8 bits | about 1.8 to 2 times | about 1.1 times |
| A zooming fractal, 10 bits | about 2.1 to 2.3 times | about 1.4 times |

The pictures were also identical with and without the assembly, and the
gains alike (1.8 to 2 times on one thread), in an arm64 Linux container,
in the x86-64 build of macOS under Rosetta, which offers SSE up to 4.2,
and in an x86-64 Linux container under Rosetta, which offers AVX2. No
machine at hand had AVX-512 or a real x86-64 processor, so the AVX-512
functions were built and linked but not run, and the Windows build was
compiled and linked but not run.

## nestegg

nestegg, the WebM demuxer of Mozilla, reads the packets of the pictures and
the sound from the WebM files of cinematic videos. It is built as a static
library by `vendor/nestegg/CMakeLists.txt`, which belongs to Phantom.

| Item | Value |
|---|---|
| Version | commit `767aab25013acefbdcc6d68a2a7a2c9081303e3f` of <https://github.com/mozilla/nestegg>, of 16 September 2026; the project publishes no releases |
| Archive | <https://github.com/mozilla/nestegg/archive/767aab25013acefbdcc6d68a2a7a2c9081303e3f.tar.gz> |
| SHA-256 of the archive | `bd597e86e5a7c00171aa56d914501e3f597ea46dbc7d432324e97da94a8a4b5e` |
| Licence | ISC licence, see `nestegg/LICENSE` |

The copy holds `src/nestegg.c`, `include/nestegg/nestegg.h`, `LICENSE`,
`AUTHORS` and `README.md`, unchanged.

## miniz 3.1.2

miniz reads and writes the zip packages of maps and missions, `.phx`, with
deflate compression, as `docs/decisions/fileFormats.md` decides; the
compression of a package's `terrain.bin` is the zip's own. It is built from
its single source file by `vendor/miniz/CMakeLists.txt`, which belongs to
Phantom, with `MINIZ_NO_TIME`, so packages carry no file times and the same
map always gives the same bytes.

| Item | Value |
|---|---|
| Version | 3.1.2, tag `3.1.2`, commit `77d0dce8627735138c51770d1799a1ef48f2117d` of <https://github.com/richgel999/miniz> |
| Archive | <https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip> |
| SHA-256 of the archive | `f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a` |
| SHA-256 of `miniz.c` | `e2c1aeb66eef9191d8c3feb164db2def2335a61d039bf04ed849f6b042433b30` |
| SHA-256 of `miniz.h` | `b53b62ed122e559b8f679e3cb787a0b0035fe87a58f909da0e44931678f4e85f` |
| Licence | MIT licence, see `miniz/LICENSE` |

The checksum of the archive matches the digest that GitHub publishes for the
release asset. The copy holds `miniz.c`, `miniz.h`, `LICENSE` and
`readme.md` of the release, unchanged.

## bc7enc

bc7enc encodes the pages of sprite sheets into BC7 blocks, which graphics
cards sample directly at a quarter of the memory of plain pixels, as
`docs/decisions/ninthMilestone.md` (D4) decides. Only `phantomPack` links
it. It is plain C in one source file, built by `vendor/bc7enc/CMakeLists.txt`,
which belongs to Phantom. The upstream repository was archived by its
author in January 2026, so this copy is its last state; its successor,
bc7enc_rdo, is C++ and would bring a second language into the build.

| Item | Value |
|---|---|
| Version | commit `f66c2e489b07138f2673a2fb3d27c1aa1d565c48` of <https://github.com/richgel999/bc7enc> |
| SHA-256 of `bc7enc.c` | `817bfa5d30a2c4702e8c387ebb5a69398034c95905f580a6b8cd4261da901058` |
| SHA-256 of `bc7enc.h` upstream | `6a129cd608eebf9f2796dd1ad4659f8c4fbe2a2ace371b728fc4ece92f449c90` |
| Licence | MIT licence or public domain (Unlicense), at the user's choice; Phantom takes the MIT licence, see `bc7enc/LICENSE` |

The copy holds `bc7enc.c`, `bc7enc.h` and `LICENSE`. One change was made
to `bc7enc.h`: its three functions that fill the parameters were declared
`inline` without `static`, which C99 and later leave without a definition
to link when the compiler does not inline them, as in a debug build; they
are `static inline` here.

## ENet 1.3.18

ENet carries the commands of multiplayer games over UDP, reliably and in
order, as `docs/decisions/seventhMilestoneFirstPart.md` decides. It is
built from its upstream sources by `vendor/enet/CMakeLists.txt`, which
belongs to Phantom and states the socket functions of the supported
platforms instead of probing for them as the upstream build does.

| Item | Value |
|---|---|
| Version | 1.3.18, tag `v1.3.18`, commit `2662c0de09e36f2a2030ccc2c528a3e4c9e8138a` of <https://github.com/lsalzman/enet> |
| Archive | <https://github.com/lsalzman/enet/archive/refs/tags/v1.3.18.tar.gz> |
| SHA-256 of the archive | `28603c895f9ed24a846478180ee72c7376b39b4bb1287b73877e5eae7d96b0dd` |
| Licence | MIT licence, see `enet/LICENSE` |

The copy holds the library's C files, its headers in `include/enet`,
`LICENSE`, `README` and `ChangeLog` of the tag, unchanged; the upstream
build files, documentation and project files are left out. In the
sanitizing builds ENet is compiled without UndefinedBehaviorSanitizer's
shift and null checks, because its fragment bits shift an int into its
sign bit and it measures headers with an offsetof of its own through a
null pointer; see `enet/CMakeLists.txt`.

## kb_text_shape 2.32

kb_text_shape shapes the texts that the glyph-by-glyph path of the fonts
cannot draw: it splits a text into runs of one direction, script and
font, picks for every character the first font of a role that has it, and
applies the OpenType rules of the fonts, which Arabic needs to join its
letters, as `docs/decisions/ninthMilestone.md` (F4) decides. It is a
single header; `vendor/kb/CMakeLists.txt` and `vendor/kb/textShape.c`,
which belong to Phantom, build it as a small static library that compiles
the implementation once. Only `phantomRender` links it.

| Item | Value |
|---|---|
| Version | 2.32, as the header names itself; commit `4eec43b4c753a42b64aa8d7fd55dbce16a70343c` of <https://github.com/JimmyLefevre/kb> |
| File | `kb_text_shape.h`, downloaded from `https://raw.githubusercontent.com/JimmyLefevre/kb/4eec43b4c753a42b64aa8d7fd55dbce16a70343c/kb_text_shape.h` |
| SHA-256 of the header | `de2619d986753a643c8243855592e91e30613816c3944e08f8104868d7e789fd` |
| SHA-256 of `LICENSE` | `6a1df426554cc040b98280f76e4d46b796c4ab845ef290c032d94a1c16e1b588` |
| Licence | zlib licence, see `kb/LICENSE` |

The copy holds the upstream header and licence unchanged; the repository's
README and images are left out.

The header states that it gives no security guarantee for untrusted font
files. Like stb_truetype, it only reads the fonts that a game folder
ships, which are trusted in the same way as the game's scripts.
