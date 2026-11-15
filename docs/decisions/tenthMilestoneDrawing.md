# The tenth milestone: drawing

## Context

The drawing track of the tenth milestone took four leftovers of earlier
notes: the glyph atlas of the fonts held four channels where one
carries the information; hills were shaded triangle by triangle, because
the terrain shader took its normal from the screen's derivatives, which
the sixth milestone's postponed list named ("smooth shading of hills
through normals in the mesh"); the materials of terrain sets could not
bring normal maps, which `terrain.md` foresaw from the start; and roads
were chains of straight decal pieces, with splines postponed by the sixth
milestone ("splines for roads"). The owner left each choice to research.
Every part below is engine core except the map format and the editor's
document, which belong to the toolkit as the map package always has
(decision 52 of the project, `engineLayers.md`); the layer of each part is
in its table.

Measurements were taken on an Apple M5 Pro through Metal, offscreen, by
`terrainDrawTest`, which draws a generated map of 1024 by 1024 cells,
twice the edge of the largest map that the simulation track of this
milestone allows (512, `tenthMilestoneSimulation.md`), so the figures
bound what a game's map costs, with rolling hills and the three materials of
the test game's highland set: a view of 1920 by 1080 pixels 600 times
and the whole map, culling nothing, 60 times, and divides the time until
the graphics card finished by the frames. Other work shared the machine,
so single runs varied by up to a third; the figures are the ranges of
five runs.

## 1. A single-channel glyph atlas

| Part | Layer | Where |
|---|---|---|
| Coverage pictures and single-channel textures | Engine | `engine/platform/graphics.c` (`GraphicsCoverage`, `graphicsCreateCoverageTexture`) |
| The text shader and its pipeline | Engine | `shaders/text.hlsl`, `engine/platform/graphics.c` |
| Runs of glyphs in the sprite batch | Engine | `engine/render/spriteBatch.c` (`spriteBatchUseCoverage`) |
| The atlas as coverage | Engine | `engine/render/fonts.c`, `engine/render/panelRenderer.c` |

The atlas is now the bytes that stb_truetype rasterises, one per pixel,
uploaded as `SDL_GPU_TEXTUREFORMAT_R8_UNORM`. `SDL_gpu.h` of the vendored
SDL 3.4 lists R8_UNORM among the formats that every back end samples, and
its back ends map it to `MTLPixelFormatR8Unorm`, `VK_FORMAT_R8_UNORM` and
`DXGI_FORMAT_R8_UNORM`; the video planes have used it since the fifth
milestone. A glyph run of the sprite batch names its coverage texture,
and the graphics layer draws it through a shader of its own that returns
the tint times the coverage, premultiplied, which is exactly what the
sprite shader returned for white glyphs whose four channels all held the
coverage. `textDrawTest` draws a pattern of every coverage value both
ways, magnified and placed between pixels so the filtering counts, over a
coloured box, and finds no difference at all (0 of 255); with the tint's
alpha left out of the shader it finds 41, so the test sees a change of
look.

An atlas of 2048 by 1024 pixels, as a game's interface reaches at the
density of two, took 8 MiB on the graphics card and 8 MiB more in main
memory, plus the 2 MiB of coverage it was filled from at every bake. Now it takes
2 MiB in each place, the bake no longer copies it, and each upload after a
new glyph moves a quarter of the bytes.

Alternatives. `SDL_GPU_TEXTUREFORMAT_A8_UNORM` would read as alpha with
black colour, which the sprite shader would still have to turn into white,
and SDL does not list it among the formats sampled everywhere (Vulkan
emulates it with a swizzle). SDL's GPU interface has no general swizzle of
texture views, which would have let R8 read as white with alpha in the
unchanged sprite shader. A flag in the sprite shader's uniforms would
have saved a pipeline, but every run of sprites would pay for the branch
and the art track of this milestone edits that shader; the text shader
samples one texture instead of four.

Limits. Text is still drawn without outlines or signed distance fields;
very large titles are rasterised at their size as before.

## 2. Terrain

### 2a. Hills shaded smoothly

| Part | Layer | Where |
|---|---|---|
| Normals of the corners from their heights | Engine | `engine/render/groundRenderer.c` (`cornerNormal`) |
| Normals in the terrain's vertices | Engine | `engine/platform/graphics.c`, `shaders/terrain.hlsl` |

Every corner of the mesh carries the normal of the ground around it,
found by central differences of its four neighbours' heights, the usual
normal of a height field; at the map's edges the corner stands in for the
missing neighbour. The normal is packed into four signed bytes beside the
corner's place (`SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM`), so a vertex
grows from 12 to 16 bytes, and the graphics card blends the normals
across each triangle. The shader shades by the blended normal against the
same light as before, so flat ground keeps exactly its colours (the packed
up normal is exactly one). When the editor changes heights, the ground
renderer sends the region grown by one cell on every side, since a
corner's normal follows its neighbours; `editorRenderTest` still requires
the refreshed terrain to draw exactly the frame of a terrain made afresh.

`terrainDrawTest` walks a row of the screen across the flank of a round
hill of a plain grey material: no two neighbouring pixels differ by more
than 1 of 255. With the normals held constant over each triangle, as the
derivatives gave them, the same row jumps by 6 at the triangles' edges,
and the test fails.

Alternatives. A texture of normals, one texel per corner like the light
of D2, sampled in the fragment stage, gives the same smoothness with
bilinear rather than triangular blending, but costs a sample per pixel
and an upload path of its own; the normals in the vertices cost nothing
per pixel and follow the mesh wherever it is drawn. Normals from the
derivatives stay faceted by nature.

### 2b. Normal maps for the materials

| Part | Layer | Where |
|---|---|---|
| `normalMap` of a material in a terrain set | Engine | `engine/terrain/terrainSet.c` |
| A texture of normal maps, one layer per material | Engine | `engine/platform/graphics.c` |
| Blending and leaning the normals | Engine | `shaders/terrain.hlsl` |
| Normal maps of the highland set | Test game | `tests/game/data/textures`, `credits.md` |

A material may name `normalMap`, a PNG of its texture's size in the
OpenGL convention, green toward the top of the image, which Blender uses
and which Poly Haven publishes as `nor_gl` and ambientCG as `NormalGL`;
Adobe's note on the two conventions
(<https://helpx.adobe.com/substance-3d-bake/common-questions/what-is-the-difference-between-the-opengl-and-directx-normal-format.html>)
explains that only the green channel differs. The field is optional:
terrain sets without it load as before, and a set whose materials have
none uploads a texture of one texel per layer and draws exactly as it did.
The shader blends the normal maps' directions by the same sharpened
weights as the colours, as splat-mapped terrains do, and leans the
corner's normal by them in a frame of tangents along the world's axes,
which is exact for terrain textured by its world position. A texture's
rows run down the image while the world's y runs north, so the top of a
normal map points south on the ground; `terrainDrawTest` checks the
direction with two one-colour normal maps, one leaning toward the image's
bottom, which makes flat ground at least a tenth brighter under the light
from the north-west, and one leaning toward the top, which makes it at
least a tenth darker. The shadows of hills (D2) and the ambient light
multiply the result as before.

The three normal maps of the highland set come from the same Poly Haven
assets as its colours, under CC0, downloaded as 1K JPEG files whose MD5
matched the Poly Haven API, scaled to 512 pixels and stored as PNG; the
credits record each download's address, size, MD5 and SHA-256 and each
stored file's SHA-256. They add about 1.7 MB to the repository.

Alternatives. Reoriented normal mapping (Barré-Brisebois and Hill,
"Blending in Detail", 2012) combines a detail map with a base normal map;
here the base is the mesh's normal, for which the frame of tangents is
the exact combination, and the materials' maps blend among themselves
linearly by weight. Tangents stored per vertex are needed only for
textures that are not laid along the world's axes.

Measurements. The view of 1920 by 1080 pixels took 0.13 to 0.18 ms before
this item, 0.15 to 0.16 ms with smooth shading alone and 0.16 to 0.18 ms
with the normal maps, the cost of three more texture samples per pixel.
The whole map took 0.28 to 0.39 ms before and 0.28 to 0.44 ms after,
within the noise of the shared machine, though its vertices are a third
larger (16 MiB for the map's 1,050,625 corners). Uploading the terrain of
the large map took 84 ms before and 105 to 120 ms after: the normals of
every corner and the mipmaps of the normal maps.

### 2c. Roads along curves

| Part | Layer | Where |
|---|---|---|
| The curve through laid points | Engine | `engine/terrain/roadCurve.c` |
| Drawing a decal along a curve | Engine | `engine/render/groundRenderer.c` (`groundRendererDrawRoad`) |
| Roads of a map and the `ROAD` section of `terrain.bin` | Toolkit | `strategy/data/mapLoader.h`, `strategy/data/mapPackage.c` |
| Laying, removing and undoing roads | Toolkit | `strategy/editor/editorLooks.c`, `strategy/editor/editorHistory.c` |
| Drawing a map's roads | Toolkit | `strategy/render/renderer.c` |
| Dragging a road | Program | `programs/phantomEdit/editorMain.c` |

A road is a decal kind of the terrain set laid along a curve through the
points that the author dragged it through. While the mouse is dragged, the
road's end follows it, and every time it lies a decal's length from the
point before, it stays as a point; letting go ends the road where the
mouse is, and a click without a drag lays nothing. The whole road is one
stroke of the editor's history. A right click removes the latest road
whose curve passes near, before decals are tried.

The curve is a centripetal Catmull-Rom spline (Yuksel, Schaefer and
Keyser, "On the parameterization of Catmull-Rom curves", 2009,
<https://cemyuksel.com/research/catmullrom_param/>), evaluated by the
recursive blends of Barry and Goldman: it passes through every laid
point, and among the parameterisations from uniform to chordal it is the
one that never forms cusps or loops within a piece. Beyond the ends, the
neighbour of each end is mirrored through it. `roadCurveTest` checks that
points on a line give evenly spaced points on that line ending exactly at
the last point, that the curve passes within three hundredths of a cell
of every laid point, that half a circle measures half the circle's
length, and that points lying unevenly apart on a line never make the
curve run backwards; with uniform knots that last check fails.

Alternatives. A uniform Catmull-Rom spline overshoots and loops where
the dragged points lie unevenly apart, which a mouse produces. Cubic
B-splines and Bézier curves are smooth but pass near rather than through
the points, or need handles that the author would have to drag; the
editor would need a second tool for them. Laying straight decal pieces
along the curve, without a format change, leaves gaps on the outside of
bends and overlaps on the inside.

The renderer walks the curve in steps of at most half a cell, chosen so
that the texture's repeats begin exactly at a step, since the decal
textures are sampled with clamped edges; across, the band is cut into
pieces of a cell, and every corner takes the ground's height, so the road
lies on the hills. The texture runs along the curve, repeating every
decal's length times the road's scale, so a road's texture must repeat
seamlessly along its length, as the test game's road and tracks do.
Pieces wholly outside the view are left out. Roads are drawn in their
order before the decals, so craters and tracks lie over them.
`editorRenderTest` lays a road around a bend and requires every pixel on
its curve to change and three quarters of them to change clearly, and
the inside of the bend to stay as the ground was; with every ninth piece
left out, it fails.

The map package's `terrain.bin` is at version 2: a `ROAD` section, written
only when a map has roads, holds the names of the road kinds and, for
each road, its kind, scale and points in Q16.16. Version 1 files read as
before, which `mapPackageTest` checks with a package of the first version
kept in `tests/fixtures/maps`, and the test game's packages were
converted anew. A map holds at most 128 roads with 2048 points in all.

Limits. A bend tighter than half a road's width folds the inside edge of
the band over itself. Roads are drawn from the map alone; craters of
play do not follow curves. Old maps keep their chains of road pieces as
decals; nothing turns them into curves.

## Versions

- The map package's `terrain.bin`: version 1 to 2, for the `ROAD`
  section; version 1 is still read.

No version of the world state, saved games, replays, the Lua interface,
the network protocol or the settings changed; roads, normal maps and the
glyph atlas reach none of them.
