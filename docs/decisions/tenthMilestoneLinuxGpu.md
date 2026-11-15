# The tenth milestone: the drawing tests on Linux

## Context

The ninth milestone gave Phantom a Linux check: `tools/linux/testInDocker.sh`
builds a Debian container, builds the engine in it and runs CTest. The
container has no graphics card and no display, so the fourteen tests that
draw or compare drawn pictures skipped themselves there, and the drawing path on Linux went
untested. The owner decided that the container should draw with a
software Vulkan driver, run every drawing test including the picture
comparisons, keep a way to run without any graphics device, and measure
how long the run takes. This note records how.

## The drawing tests in the container

| Part | Layer | Where |
|---|---|---|
| The container with Mesa's lavapipe and SDL's offscreen video driver | Tooling | `tools/linux/Dockerfile` |
| The run with a driver, the run without one (`--no-gpu`), the check that nothing was skipped | Tooling | `tools/linux/testInDocker.sh` |
| At most one offscreen frame in flight | Engine | `src/engine/platform/graphics.c`, `platformState.h` |

### The driver: lavapipe

SDL's GPU interface draws on Linux through Vulkan, and the shaders reach
it as SPIR-V (`shaders/compiled/*.spv`). Disassembled, every one of them
is SPIR-V 1.0 with only the `Shader` capability and the `GLSL450` memory
model, so any Vulkan 1.0 driver can run them. SDL's Vulkan back end also
asks the device for `independentBlend`, `imageCubeArray` and
`sampleRateShading` and for the `VK_KHR_swapchain` extension
(`vendor/sdl/src/gpu/vulkan/SDL_gpu_vulkan.c`), and it accepts a device
that runs on the processor unless the program demands hardware
acceleration, which Phantom does not.

Mesa's lavapipe, the Vulkan driver built on llvmpipe, offers all of that,
and BC7 textures too, so even the compressed-sprite run takes its BC7
path in the container. It comes with Debian's `mesa-vulkan-drivers`, and
the Vulkan loader comes with `libvulkan-dev`, which the container already
installed for SDL's headers. No vendored code and no download beyond
Debian's packages is needed.

The alternatives lost on what they need: SwiftShader, Google's Vulkan on
the processor, is not packaged by Debian and would have to be built from
source and pinned; a real graphics card cannot be handed into Docker on a
Mac at all.

### The display: SDL's offscreen video driver

SDL chooses its GPU back end through the video subsystem, and the Vulkan
back end only offers itself when the video driver can make Vulkan
surfaces. In a container SDL finds no X11 or Wayland display, and its
dummy driver has no Vulkan. Its offscreen driver has: it loads the
Vulkan loader and asks for `VK_EXT_headless_surface` where the driver has
it (`vendor/sdl/src/video/offscreen/SDL_offscreenvulkan.c`). SDL tries
the offscreen driver only when asked, so the container sets
`SDL_VIDEO_DRIVER=offscreen`. The tests draw into offscreen images and
read them back, so no window is ever shown and no X server (Xvfb) is
needed. Xvfb was the alternative; it adds a process to start and a
display to wait for, for nothing that the tests use.

### Debian 13 instead of Debian 12

The first runs on Debian 12 (bookworm, Mesa 22.3.6, loader 1.3.239)
drew every picture correctly, but the front end test grew to 7.7 GB in
about ten seconds and was killed by the kernel; Docker's machine has
8 GB. Debian 13 (trixie, Mesa 25.0.7, loader 1.4.309, Clang 19) runs the
same test in 117 MB. The memory was lost inside the older lavapipe:
with the same engine code the two releases differ by a factor of
twenty. Debian 13 is also the current stable release, which is what the
container meant to be ("the build a Linux player's machine gets"), and
its lavapipe has `VK_EXT_headless_surface`, which Mesa 22.3 lacked. The
image is pinned by its digest. The build lives in a new volume,
`phantom-linux-trixie-build`, so a build of the older compiler is never
reused; the old volume `phantom-linux-build` can be removed.

### At most one offscreen frame in flight

On a window, `SDL_WaitAndAcquireGPUSwapchainTexture` holds the program
back when the device falls behind. Offscreen frames had no such brake:
`graphicsDrawFrame` submitted each frame and returned. A real graphics
card keeps up, but lavapipe draws a 1280 by 720 frame slower than the
front end test makes them, so frames and their transfer buffers queued
without end. Even on Debian 13, without the brake the front end test
crashed at 1.2 GB (signal 11); on Debian 12 it reached the 8 GB limit.
Now an offscreen frame is submitted with a fence, and the next frame
waits for that fence before it starts. The processor still prepares the
next frame while the device draws the last, so a fast device loses
nothing, and the test on macOS takes as long as before. This is part of
the engine core: any game that draws without a window needs it.

The front end test is the check: with the brake taken out it fails in
the container, by a crash on Debian 13 and by the kernel's kill on
Debian 12; with the brake it passes on both and on macOS.

### Tolerances

None had to change. Every picture comparison of the suite compares two
pictures drawn by the same device: `compressedFrameMatches` compares the
crossing drawn from PNG pages with the one drawn from BC7 pages (0.008
levels of mean difference on lavapipe, the same as on the Mac's Metal,
against a limit of 3), and the render, sprite, sidebar, editor and video
tests check colours they computed themselves, with their own margins,
which lavapipe meets. There are no stored reference pictures, so no
tolerance against another device was needed. For the record, the same
frames drawn by lavapipe and by Metal differ by a mean of 1.03 levels in
the front view, 0.61 in the isometric view and 0.001 on the skirmish
screen of the front end; a future test against stored pictures would
need a limit of that order, chosen per picture.

### A run without a graphics device

`tools/linux/testInDocker.sh --no-gpu` sets `VK_DRIVER_FILES` to a file
that does not exist, which leaves the Vulkan loader with no driver, as on
a machine without a graphics card. Device creation fails, the message
matches the tests' skip pattern (`noGraphics` in `tests/CMakeLists.txt`),
and the thirteen drawing tests and the comparison that depends on them
report themselves skipped. That run keeps its own build volume
(`phantom-linux-trixie-nogpu-build`), because pictures that a run with a
driver left behind would otherwise stand in for the ones it skips.

A run with the driver fails when any test reports itself skipped: a test
that cannot reach the device skips rather than fails, so with lavapipe
installed a skip means the drawing went untested. The script reads
CTest's log (`--output-log`) for skipped tests after the run.

### Measured

On an Apple M-series Mac with Docker 29.9 (18 processors, 8 GB for
Docker), with the ARM64 image:

| Run | Time |
|---|---|
| Building the image without cache, once | 59 s |
| First run on an empty build volume: configure, build, all tests | 59 s, of which the tests 13.6 s |
| Later run, nothing to build | 18.5 s, of which the tests 16.6 s |
| `--no-gpu`, first run on its own empty volume | 49.5 s, of which the tests 13.0 s |

With lavapipe, 115 of the 116 tests pass and none is skipped; without a
driver, 101 pass and 14 are skipped. The one failure in both is
`savedGameTest`, which fails the same way on macOS in a fresh build (see
Limits). The slowest drawing tests on lavapipe are `renderTest` (8.4 s),
`frontEndTest` (4.5 s), `sidebarTest` (4.2 s) and `spriteTest` (4.1 s);
in parallel they hide behind the other tests, so drawing adds little to
the run.

## Limits

- Lavapipe is a conformant Vulkan driver, but it is not a graphics card:
  driver bugs of real cards are not found here, and the pictures differ
  from Metal's by about one level on average.
- The image is an ARM64 one on an Apple Mac; on an x86-64 machine Docker
  builds the x86-64 image of the same digest, which was not measured.
- Debian's packages follow its point releases, so a later rebuild of the
  image may bring a newer Mesa than 25.0.7.
- `savedGameTest` failed in every fresh build, on Linux and on macOS: it
  asked a run to replay `short.phr` before the test had written that file
  (`tests/savedGameTest.c`, the refusal "brings its own start"). It
  passed before only where an older build had left the file behind. The
  test now records the replay first, so it passes in a fresh build.
- `compressedSpritesPack` expected 24 pages, which needed the normal and
  glow pages that `.gitignore` kept out of the repository; a fresh clone
  or worktree had only 12, and the test and the three after it failed
  there. The runs above were made with those pages copied in from the
  main checkout. The art track of this milestone committed those pages,
  and the test now expects 48 (`tenthMilestoneArt.md`).

Sources: the vendored SDL 3.4.20 source named above; Mesa's llvmpipe
page (<https://docs.mesa3d.org/drivers/llvmpipe.html>); the Vulkan
loader's description of `VK_DRIVER_FILES`
(<https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderInterfaceArchitecture.md>);
Debian's `mesa-vulkan-drivers` package
(<https://packages.debian.org/trixie/mesa-vulkan-drivers>); and
`vulkaninfo` and `spirv-dis` run in the containers.
