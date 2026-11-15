# Tools

The scripts in this folder serve the people who work on Phantom. The
build itself never runs them.

| Script | Purpose |
|---|---|
| `format.sh` | Formats `src/`, `include/`, `tests/`, `fuzz/` and `templates/` with clang-format, or only reports with `--check` |
| `tidy.sh` | Runs clang-tidy over `src/`, `tests/` and `fuzz/`, using a configured build folder |
| `sineTable.sh` | Prints the sine table that `src/engine/core/angle.c` contains |
| `compileShaders.sh` | Translates the HLSL shaders in `shaders/` and writes their hash manifest |
| `blender/renderSprites.py` | Renders the sprite frames of one model in Blender; the art tool `phantomArt` runs it |
| `blender/modelKit.py` | The helpers that the model scripts of a game build their models with |
| `video/makeTestVideo.sh` | Renders the test video of the proving ground in Blender and encodes it into WebM with ffmpeg |
| `video/renderTestVideo.py` | The Blender script that films the test models for the test video |
| `video/makeFormatTestVideos.sh` | Synthesizes the 10-bit and the transparent test videos with ffmpeg |
| `video/muxAlphaWebm.py` | Joins a colour and an opacity WebM into one transparent WebM, the opacity in BlockAdditional 1 |
| `terrain/makeTestDecals.py` | Draws the test decals of the proving ground (road, crater, tracks) as PNG files with the standard library alone |
| `docs/makeReference.py` | Writes `docs/reference/c.md` and `docs/reference/lua.md` from the public headers and the Lua interfaces; `--check` fails when they are stale, as the test `referenceCheck` runs it |
| `linux/testInDocker.sh` | Builds Phantom and runs its tests on Linux in a Debian container (`linux/Dockerfile`), with the repository mounted read-only and the build kept in a Docker volume; the tests that draw run on Mesa's lavapipe, or skip with `--no-gpu`; extra arguments go to ctest |
| `audio/makeTestSounds.py` | Synthesizes the test sounds and music of the proving ground and writes them as FLAC masters with the `flac` program |

## Translating shaders

`compileShaders.sh` turns every `shaders/name.hlsl` into SPIR-V, Metal
Shading Language and DXIL in `shaders/compiled/`, one file per format for
the vertex stage and one for the fragment stage, and writes
`shaders/compiled/manifest.txt` with the SHA-256 of every source and every
output. The outputs and the manifest are committed together with the
shader, as `docs/decisions/shaders.md` explains, and the `shaderCheck`
test fails when they no longer match the sources. Only whoever changes a
shader needs the translator.

The script runs the `shadercross` program of SDL_shadercross. It looks
for it in the `SHADERCROSS` environment variable, then in
`~/Developer/tools/sdlshadercross/current/bin/shadercross`, and then on
the `PATH`. The tool lives outside the repository.

### How SDL_shadercross was obtained

SDL_shadercross has no tagged releases. Its continuous integration on
GitHub builds the tool for every commit to its main branch and publishes
the result as build artifacts, so the macOS build was taken from there:

| Item | Value |
|---|---|
| Project | <https://github.com/libsdl-org/SDL_shadercross> |
| Workflow run | Build, run 33781992136 on main, 3 September 2026 |
| Artifact | `SDL3_shadercross-macos-arm64` |
| Archive | `SDL3_shadercross-3.0.0-darwin-arm64-x64.tar.gz` |
| SHA-256 of the archive | `0836ec296bf928f85ce6c9af317f60669207991a30e749d6a31fa23d552883ff` |

The archive was downloaded with `gh run download 33781992136 -R
libsdl-org/SDL_shadercross -n SDL3_shadercross-macos-arm64`, unpacked into
`~/Developer/tools/sdlshadercross/unpacked/`, and the link
`~/Developer/tools/sdlshadercross/current` points at the unpacked folder.
The build is a universal binary for Apple silicon and Intel Macs.

The archive brings everything that the translation needs. Microsoft's
DirectX Shader Compiler (`libdxcompiler.dylib`) compiles HLSL to SPIR-V
and to DXIL, its validator (`libdxil.dylib`) signs the DXIL containers,
and SPIRV-Cross (`libspirv-cross-c-shared.dylib`) writes the Metal
Shading Language. DXIL output therefore works on a Mac, and the DXIL files
in `shaders/compiled/` are validated and signed.

The artifacts of a workflow run expire after some time. To refresh the
tool, take the newest successful run of the Build workflow on main,
download the macOS artifact in the same way, and record its run and
checksum here. Building it from its sources with CMake is the
alternative when no artifact is available.

## Rendering sprites

The scripts in `blender/` run inside Blender 5.3, started without a window
by `phantomArt render`, as the main README describes. `renderSprites.py`
reads a job file that the art tool writes, imports the model script that
the job names, and renders every part, facing and animation frame of the
model in each camera view that the job names, the game's view or both,
with Cycles on the processor. It empties a view's folder first, turns the
passes of every render into the colour, mask, shadow, normal and emissive
layers of a frame and writes them as PNG files, together with a
`layout.txt` that gives the render size, the anchor, the selection bounds
and the pivots of turning parts for every facing. It uses only Blender's
own Python modules, among them OpenImageIO and NumPy, so no add-on is
needed. `phantomArt` runs several Blenders at once, one model each, and
`docs/decisions/tenthMilestoneArt.md` explains the pivots and the jobs.

`modelKit.py` gives the model scripts their building blocks: boxes,
cylinders and spheres, plain materials, glowing materials and the house
material that marks the owner's colour. Both scripts are part of the
render key, so changing either of them renders every model again.
`docs/decisions/thirdMilestoneSecondPart.md` explains the camera, the
light, the layers and the choice of Cycles.

## Making the test videos

`video/makeTestVideo.sh` renders the frames of `video/renderTestVideo.py`
in Blender, a camera that circles the proving ground's test models, and
encodes them with the test music into `tests/game/data/videos/tour.webm`
(1920 by 1080) and `tourSmall.webm` (480 by 270), with AV1 pictures and
Opus sound, as `docs/decisions/cinematicVideo.md` decides. It needs
Blender and an ffmpeg with the encoders libsvtav1 and libopus, and it takes
a few minutes. The subtitles beside the videos are written by hand.

`video/makeFormatTestVideos.sh` synthesizes two small videos of two
seconds with ffmpeg's lavfi sources into `tests/fixtures/videos`:
`deepColor.webm`, whose 10-bit pictures geq draws straight in
`yuv420p10le` with a tone beside them, and `transparent.webm`, test bars
whose opacity is a moving disc with a soft edge. No encoder writes the
opacity of AV1 into WebM, so the script encodes the opacity as a second
stream and `video/muxAlphaWebm.py` joins the two, as
`docs/decisions/tenthMilestoneVideo.md` describes. Both need an ffmpeg
with libsvtav1 and libopus; the muxer needs only Python.
