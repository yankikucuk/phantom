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
