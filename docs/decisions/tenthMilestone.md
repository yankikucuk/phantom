# The tenth milestone: the leftovers of the engine

## Context

After the ninth milestone the owner went through the list of open
decisions and chose to go on with the engine before the first game
(decision 66 of the project). Most of the items that the postponed lists
of earlier milestones still carried were accepted: damaged power plants
that make power in proportion to their health, missions that create
buildings, maps of 512 by 512 cells, units that start moving while their
route waits, turrets that turn about their own pivot with their shadows,
music that follows the battle as the game's data describes it, every
leftover of the video, better resampling, the SIMD code of libopus, more
than two speakers, and the drawing tests on Linux through a software
Vulkan driver. Three choices were left to research: a single-channel glyph
atlas, the normal maps, smooth shading and curved roads of the terrain,
and the improvements of the art tool. Decision 67 then settled how
waiting units walk (see the simulation track below).

The work ran in six tracks side by side, each in its own branch, merged
into `main` afterwards. Each track wrote a note of its own with the
alternatives it researched, its measurements and its limits; this note
is the overview. Every part was placed by the criterion of the ninth
milestone's Context: the engine's core when any game needs it and it
names nothing of the genre, the strategy toolkit when it is particular to
strategy games or works on the toolkit's systems, the network when it
carries what machines exchange. No track touched the network.

## The tracks

| Track | Note | Layers |
|---|---|---|
| The simulation | [tenthMilestoneSimulation.md](tenthMilestoneSimulation.md) | Toolkit; the public interface for `phantomMissionCreateBuilding` |
| The art | [tenthMilestoneArt.md](tenthMilestoneArt.md) | Toolkit and the art tool; engine core for the frame index, the shadow mask, child processes and the render key |
| Drawing | [tenthMilestoneDrawing.md](tenthMilestoneDrawing.md) | Engine core; toolkit for the roads of the map format and the editor |
| Audio | [tenthMilestoneAudio.md](tenthMilestoneAudio.md) | Engine core for the mixer, the resampler and the device; toolkit for the battle that the music follows; vendored libopus and the Speex resampler |
| Video | [tenthMilestoneVideo.md](tenthMilestoneVideo.md) | Engine core; toolkit for the intro of `game.lua`, `mission.onVideoEnded` and the keys of a match; vendored dav1d; tooling for the fixtures |
| Linux | [tenthMilestoneLinuxGpu.md](tenthMilestoneLinuxGpu.md) | Tooling; engine core for the brake on offscreen frames |

- **The simulation.** A building that says `powerFollowsHealth` makes the
  share of its power that its health is of its maximum, rounded down.
  Missions create buildings with `world.createBuildings` and
  `phantomMissionCreateBuilding`, finished or rising as if placed, with or
  without the rules of placement. Maps reach 512 by 512 cells, every cell
  may hold resources, and harvesters find fields through an index of
  squares of 16 cells. A unit whose route waits in the queue walks legs
  toward its goal until its own plan begins.
- **The art.** A turning part turns about the `pivot` of its recipe, and
  its shadow turns with it; the frame index carries the pivot of every
  facing. Sprite shadows are gathered in a shadow mask, so shadows that
  overlap darken once. `phantomArt` runs several Blenders at once
  (`--jobs`), renders and packs only the game's view unless
  `--both-views` asks for both, keeps Blender's version in the render
  key and clears a view's frames before it renders.
- **Drawing.** The glyph atlas holds one channel and text has a shader of
  its own. Hills are shaded smoothly by normals in the mesh, materials
  may bring a `normalMap`, and roads are laid along centripetal
  Catmull-Rom curves, stored in a `ROAD` section of `terrain.bin`.
- **Audio.** `battleMusic` in `audio.lua` changes the music with the
  battle, with hysteresis, while a mission's `playMusic` holds. Sounds
  that are not at 48 kHz are resampled by the Speex resampler at quality
  10. libopus runs its NEON, SSE and AVX2 code. The mixer renders the
  device's quad, 5.1 or 7.1 layout and pans by the place on the screen.
- **Video.** `game.lua` may name an `intro` that plays before the menus
  (`--no-intro` leaves it out); missions hear `mission.onVideoEnded(name)`
  on the tick after their cut-scene; cut-scenes pause with P and seek
  with the scrolling keys; `volume.video` sets the sound of videos;
  dav1d runs its arm64 and x86-64 assembly; pictures may have 10 bits;
  and a video may carry its opacity as a second AV1 stream.
- **Linux.** The container moved to Debian 13 and draws with Mesa's
  lavapipe through SDL's offscreen video driver, so every test runs there
  and a skipped test fails the run; `--no-gpu` hides the driver. An
  offscreen frame now waits for the one before it.

The lead decided the one change of direction: decision 66 asked waiting
units to walk the coarse route, but a waiting unit has none until the
planner reaches it, and giving each its own would cost most of a plan.
They walk a greedy path inside a window of 33 by 33 cells toward the goal
instead, with a budget of their own, which meets the intent that units
start at once (decision 67).

## Versions

| Format | Change | Why |
|---|---|---|
| The engine (`project` in `CMakeLists.txt`) | 0.1.0 to 0.2.0 | Additions to the public interface; a host refuses a machine of another version, so builds with and without the milestone never play together |
| The simulation section of saved games | 6 to 7 | The rule `waitingUnitsWalk` and the flag `waitsInPlace`; version 6 still reads, without the rule |
| Replays | 6 to 7 | The same rule; older replays play without it |
| The mission's saved section | 3 to 4 | The cut-scene that a mission waits for; versions 1 to 3 still read |
| The Lua interfaces (`luaInterface.h`) | 2 to 3 | `world.createBuildings` and `mission.onVideoEnded`, one version for both |
| The frame index of sprites | 1 to 2 | The pivots and the shadows of turning parts; format 1 still loads |
| The art tool's job file | 1 to 2 | Every model renders once again |
| `terrain.bin` of map packages | 1 to 2 | The `ROAD` section; version 1 still reads |

The network protocol and the settings did not change: `volume.video` is a
new key that older engines ignore. `powerFollowsHealth` enters the
definitions hash only when a building sets it, and the intro and
`battleMusic` stay out of it, so other games keep their hashes and their
replays.

## What stays open

The owner set these aside in decision 66, and they stay open:

- Picking units by the pixels of their sprites.
- Matchmaking and ways through routers (NAT).
- Testing on a real Windows machine; the Windows build is cross-compiled
  and linked but not run, and so are the AVX2 code of libopus and the
  AVX-512 code of dav1d.
- The whole bidirectional algorithm of Unicode (UAX #9); the ninth
  milestone's F4 reads right-to-left runs in a simpler way.
- The licence and the public repository on GitHub.

The limits that each track names stay as well, among them: waiting units
walk greedy legs that a maze can lead astray; music must still be at
48 kHz; the C interface of missions has no handler for the end of a
cut-scene and panel videos report no end; HDR video is not drawn as
such; shadows still lie on flat ground; and old maps keep their roads as
chains of decals.
