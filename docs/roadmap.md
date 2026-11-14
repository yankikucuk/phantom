# Roadmap

## The first milestone: the skeleton

The first milestone lays the foundations and contains no gameplay yet.

The project gets its CMake presets for a normal build, a debug build and
a build with sanitizers, and the README explains how to build, run and
test the engine. SDL3 and Lua 5.5 are copied into the `vendor` folder at
pinned versions, and Lua receives its deterministic mode.

The core library provides memory arenas and pools, handles with
generation counters, Q16.16 fixed-point math with 64-bit intermediate
results, the engine's own random number generator and a hash of the
simulation state. The build fails if the simulation library contains
`float` or `double`.

The main loop opens a window and clears it through the GPU interface of
SDL3. The simulation runs at a fixed 30 ticks per second, and the
renderer interpolates between ticks.

Unit tests cover the core library, and a determinism test runs the
simulation twice with the same input and requires the same hash on every
tick. clang-format and clang-tidy are configured as well.

## The second milestone: the first playable slice

The second milestone produces the first version that can be played.

Lua definitions describe an infantry unit, a light vehicle and a
building, and a small test map has flat ground with a few rock areas
and simple coloured materials. Simple placeholder shapes that show the
direction of each unit stand in for the real sprites, so this milestone
does not wait for the Blender pipeline.

The front camera view works with scrolling and with picking points on
the map. The player can select units with a click or by drawing a box,
and move and attack commands travel through the command queue. Route
finding uses A* on the grid together with simple local avoidance, and
weapons, damage, health and death work. Finally, replays can be recorded
and played back, and a test checks that two runs of the same game are
identical.

## Later milestones

The third milestone adds the sprite pipeline from Blender, blended
terrain, the isometric view and hierarchical route finding. The fourth
adds production, the economy, buildings and Lua missions. The fifth adds
the computer opponent in Lua, saved games, audio and video. A map editor
and multiplayer follow after that.

## Platforms

Windows builds are produced by cross-compiling on a Mac with Clang and
MinGW, and they are tested on a real Windows machine. Linux builds are
tested in a Docker container on the Mac.
