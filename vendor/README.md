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

Lua runs the game definitions, the mission scripts and, later, the
computer opponent. It is built as a static library by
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
  script host in `src/script` removes them from the states that run in
  the simulation.
- The state is created with `lua_newstate` and a fixed hash seed instead
  of `luaL_newstate`, which picks a random seed and would make the order
  of `pairs` differ between runs.
- `math.random` keeps its own randomly seeded generator, so the script
  host removes it, together with `math.randomseed`, from every state.
  Mission scripts will receive the engine's generator when they arrive.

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
