# Decisions of the first part of the third milestone

## Context

The first part of the third milestone moves drawing onto the graphics
card, blends the terrain materials, adds the isometric view and builds
the hierarchical route finding with flow fields. The decisions on
shaders, terrain, the two camera views and route finding say where the
engine is heading, but building this part required a number of smaller
choices that they do not cover. This document records those choices, the
reasons behind them, the measurements that guided them, and the parts
that were left for later.

## Decision

### Shaders and their translation

There are two shaders, `shaders/sprite.hlsl` and `shaders/terrain.hlsl`,
and each holds the entry points `vertexMain` and `fragmentMain`. The
script `tools/compileShaders.sh` writes one file per stage and format
into `shaders/compiled`, such as `terrainFragment.msl`, together with
`manifest.txt`, which lists the SHA-256 of every source and every output.
The translator is a build of SDL_shadercross taken from the project's
continuous integration, as `tools/README.md` describes. It brings
Microsoft's DirectX Shader Compiler and its validator, so the DXIL files
are produced on a Mac and are validated and signed.

The build turns the translations into a generated C file with
`cmake/embedShaders.cmake`, and the platform layer hands the GPU device
the format its backend reads: SPIR-V when the device takes it, then DXIL,
then Metal Shading Language. The test `shaderCheck` recomputes the hashes
of the manifest with CMake alone, and `shaderCheckDetectsChanges` proves
that it fails on a changed source. The file `.gitattributes` keeps the
shader files byte for byte as committed, because a conversion of line
endings on Windows would otherwise break their hashes.

### Drawing on the graphics card

The platform layer owns the GPU device and two pipelines, and it remains
the only part of the engine that uses SDL. The renderer builds a whole
frame on the processor and hands it over at once: the terrain, a list of
quads and the placeholder atlas. A frame is one command buffer, in which
a copy pass uploads the quads and a render pass clears the target, draws
the terrain and then the quads. There is no depth buffer, because the
entities are drawn from the back of the view to the front, ordered by the
screen height of the point where they stand on the ground and then by
their index, and the terrain is still flat.

Each quad of the sprite batch has four corners in window coordinates, so
that a quad can be any four-sided shape on the screen. The quads share
one vertex buffer and one index buffer, which grow by doubling, and a
frame holds at most 65536 quads. Instancing was not needed, because the
placeholder shapes are projected onto the ground and therefore have
arbitrary corners. The graphics card rasterises at the pixel size of the
window's drawable, so the picture is sharp on high-density displays.

Until the Blender pipeline exists, the atlas is generated when the
renderer starts. It has the two layers of a rendered sprite: premultiplied
colours, and a mask whose red channel marks the parts that take the
owner's colour. The shader multiplies the masked part by the owner's
colour, so a sprite's shading survives in every team colour. Buildings
and vehicle bodies are drawn as their outlines on the ground, projected
through the camera, in the atlas's owned region, and infantry are discs.
Health bars, selection frames, markers, the selection box and shot lines
are quads of the same batch, so the whole frame needs two draw calls.

A platform can also draw into an offscreen image of a fixed format, which
`graphicsReadFrame` reads back. The option `--dump file.png` of a headless
run uses it to save the last tick in an image just large enough to show
the whole map with a margin of 32 pixels, and the render test reads
pixels from such an image. SDL chooses the GPU backend through its video
subsystem, so even an offscreen platform starts that subsystem, although
it opens no window. The drawing on the processor of the second milestone
is gone.

### Blended terrain

A terrain set is a file `terrain/<name>.lua` in the game folder. It gives
the strength of the noise at the borders between materials and lists up to
eight materials, each with a name, a PNG texture inside the game folder,
the terrain class it stands for and the number of cells that one repeat
of its texture covers. All textures of a set must have the same size. The
first material of a class paints that class, and every class needs one.
Terrain classes therefore no longer carry a colour. A set's name may only
contain letters and digits, so that it cannot name a file outside the
terrain folder.

A map names its terrain set and chooses two or four material weights per
cell along each edge. It also has a height for every corner of every
cell, which is zero everywhere for now and is part of the map's hash.
The weights are generated from the cell layer until the map editor paints
them: every sample takes the material of its cell's class, and a box of
one cell, summed along rows and then along columns, softens each border
over about one cell. They are stored as the material section of
`terrain.bin` will store them: layers of four materials with one byte
each, row by row from the southern edge.

The terrain shader samples the weights between their sample points,
raises or lowers each weight by value noise of two octaves, whose lattice
values come from the integer hash of Jarzynski and Olano, raises the
result to the eighth power and normalises it. The strongest material
therefore wins clearly, and two materials meet along a narrow, ragged
seam instead of a smooth gradient. Every material tiles over the world at
its own scale and has mipmaps. The mesh has one vertex per cell corner
and is drawn whole.

The test game's highland set uses three CC0 textures from Poly Haven,
scaled to 512 pixels, whose sources and authors are recorded in
`games/proving/textures/credits.md`.

### The isometric view

A game chooses the projection `"front"` or `"isometric"` in `game.lua`,
and the option `--view` overrides that choice for one run. The camera
describes both views by the screen offsets of one world unit to the east
and one to the north, so drawing, the terrain mesh, picking, scrolling and
the order of drawing share all of their code.

The isometric camera faces north-east, so east points up and to the right
on the screen and north up and to the left. It foreshortens the ground as
an orthographic camera at the game's pitch does: a cell is the sine of the
pitch times as tall as it is wide across, which makes it twice as wide as
tall at 30 degrees and the square root of two times as wide at the test
game's 45 degrees. The front view keeps the ground at full scale, so that
its grid stays square, as the first slice built it.

Picking inverts the camera's projection on the ground plane. The arrow
keys and the edges of the window scroll in screen directions, so the
picture slides the same way in both views. The front view keeps its edges
over the map, while the isometric view, which shows the map as a diamond,
keeps its centre over the map. A building is picked where the ground under
the mouse lies in its footprint, which works in both views.

### Hierarchical route finding

The grid is divided into clusters of 16 by 16 cells, and every movement
class has its own graph over them. Along each border between two
clusters, the positions where the cells on both sides can be entered form
runs, and the middle cell of each run on each side becomes a node. The two
nodes of a run are linked by one straight step. A border of 16 cells has
at most eight runs, so each side of a cluster has eight fixed node slots,
and rebuilding one border never renumbers the nodes of another. The costs
of the cheapest ways between the nodes inside a cluster are kept in a
table of 32 by 32 entries per cluster, measured by one search inside the
cluster from each node.

A diagonal step across the corner where four clusters meet is not an
entrance. Corners of blocked cells are never cut, so such a step can
always be replaced by two straight steps through a neighbouring cluster,
and no route is lost.

A building that appears or disappears marks the clusters its footprint
touches. Before the route system searches anything, it rebuilds the
borders of the marked clusters and the cost tables of those clusters and
their four neighbours. The work is bounded by the size of a building, so
it is not counted against the route budget. Plans and flow fields that
relied on a changed cluster start over.

The planner first searches a goal in the unit's own cluster inside that
cluster. Otherwise it links the start and the goal to the nodes of their
clusters with searches inside those clusters, searches the coarse route
over the cluster graph with the octile distance as its estimate, and
finally runs A* limited to the corridor of clusters along the coarse
route. When the goal cannot be reached, the coarse route ends at the node
closest to it, and the detailed route at the closest reachable cell in
the corridor.

The first version refined the coarse route node by node instead, with a
search inside each cluster between two consecutive nodes. On random maps
its routes cost 11 percent more than the best routes on average and up to
7.7 times as much on short ones, because every route had to pass through
the middle of every entrance. The search in the corridor costs 0.6
percent more on average. The planner test therefore requires that a
planned route reaches a goal exactly when plain A* does and costs at most
1.3 times the best cost plus two straight steps; the worst case seen was a
short route at 1.39 times its cost, within the two steps.

Every tick has a budget of 16384 nodes taken from open lists, counting
both cells and cluster nodes. The first slice used 4096. With 16384, a
thousand routes ordered at the same moment are all planned after 329
ticks instead of 1307, and the longest tick takes about 1.3 ms, far below
the 33 ms that a tick may take at 30 ticks per second. The flow fields may spend half of it first, whatever they leave
passes on to the single routes, and whatever those leave passes back.
Searches inside one cluster always finish once begun, so the budget can be
overdrawn by one cluster's worth of cells. A route still keeps 32
waypoints, and a longer route is planned again from where the unit stands
once it has used them.

All memory is taken from the world's arena when the world is created.
The world has three cell searchers of 32 bytes per cell: one for searches
inside clusters, one for the planner's corridor search and one for the
flow fields. The flow fields add 32 bytes per cell, and each movement
class needs 4352 bytes per cluster for its nodes and cost table. A map of
512 by 512 cells with two movement classes takes 44 MB in all.

### Flow fields

A move command that holds at least eight units of one movement class gives
those units a shared flow field, and at most eight fields exist at once. A
large order arrives as several commands of up to 64 units, and commands
of one class with the same goal share one field while it still waits for
its turn. A group that finds no free field searches its routes alone.

A field is computed in two steps, within the route budget, one field at a
time in the order of the slots. A reverse search over the cluster graph
starts from the goal and runs until it has reached a node in every
member's cluster, and the clusters along the coarse routes from those
nodes to the goal form the field's corridor. A reverse search over the
corridor's cells then measures the cost of every cell's way to the goal,
and the field keeps those costs.

Members wait while their field is computed. Then each member steps
toward the neighbouring cell from which the way to the goal is cheapest.
A member leaves the field for a route of its own once it is within three
cells of its own goal, or once it is no more than two cells farther from
the group's goal than its own goal is, because the last stretch differs
for every member; it also leaves when the field does not cover its cell.
Each member keeps its own goal in the square rings of the first slice.
The fields' states and goals enter the state hash; their costs follow from
those and from the map.

### Measured performance

These figures were measured on the development Mac with the default
preset; other machines will differ.

| Measurement | Result |
|---|---|
| Crowd test, 524 units on the crossing | 0.52 to 0.54 ms per tick on average, 1.1 ms at most |
| Group test, 100 units through a gap while it narrows | all arrive after 632 ticks |
| Building the clusters of 512 by 512 cells, two classes | 113 to 130 ms |
| 100 random routes on that map, plain A* | 14157 nodes and 1.4 ms per route |
| The same routes, hierarchical | 5051 nodes and 0.5 ms per route |
| 8 groups of 64 units, flow fields ready | after 41 ticks |
| 1000 single routes ordered within 16 ticks, all planned | after 1307 ticks |
| Tick time with 2000 units during that work | 0.79 ms on average, 1.0 ms at most |

With a budget of 16384 nodes the thousand routes take 329 ticks at 1.3 ms
per tick on average and 1.9 ms at most, and with 65536 nodes they take 83
ticks at 1.4 ms on average and 6.9 ms at most.

## Consequences

The engine now draws on the graphics card in both views, its terrain is
painted with materials, and groups move with shared flow fields. These
parts were left for later:

- A unit that waits for its route stands still. routeFinding.md asks it
  to move along the coarse route while the detailed route is planned,
  which matters when many routes are ordered at once. (Since the tenth
  milestone a waiting unit walks legs toward its goal;
  tenthMilestoneSimulation.md.)
- Terrain heights stay zero. Real heights need a depth buffer, picking
  against the height field instead of the ground plane, and heights and
  slopes in the simulation's grid. (Done in the sixth milestone: entities
  stand on the heights, picking follows them, and slopes slow climbing
  units since the ninth milestone, B5.)
- The binary `terrain.bin` and the `.phx` packages are still to come; the
  generated weights already have their layout. (Done in the sixth
  milestone.)
- Decals, props, normal maps for the materials and lighting are not drawn.
  (Decals and props came in the sixth milestone; lit sprites and the
  shadows of hills in the ninth, D1 and D2; normal maps for the materials
  in the tenth, `tenthMilestoneDrawing.md`.)
- The terrain mesh is drawn whole every frame. Large maps will need it cut
  into pieces that are drawn only when visible. (Done in the ninth
  milestone, D3.)
- Sprites rendered from Blender, with direction frames, BC7 atlases and
  mip levels, belong to the second part of this milestone. (Done there;
  BC7 followed in the ninth milestone, D4.)
- The footprint shown while placing a building waits for building
  placement, and the map editor waits for its milestone. (Done in the
  fourth and sixth milestones.)
- Members of a flow field keep their own goals but no formation on the way.
  (A move in formation came in the ninth milestone, B2: every member keeps
  its offset from the group's middle at the slowest member's pace.)
- Flying units still have no movement of their own. (Done in the ninth
  milestone, B1.)
- The memory of the cluster tables and the per-cell arrays should be
  tuned for maps of 1024 by 1024 cells, where it would grow to about
  four times the figure above, more with more movement classes. (The
  tenth milestone set the largest map at 512 by 512 cells and measured
  what it costs; tenthMilestoneSimulation.md.)
- The GPU tests skip themselves without a graphics card, so they do not
  yet run in the Linux container, and the DXIL shaders have so far only
  been built, not run on Windows. (The Linux container now runs every
  test but those that draw, which still skip there; see the ninth
  milestone, A4. Since the tenth milestone the drawing tests run there
  too, on Mesa's lavapipe; see `tenthMilestoneLinuxGpu.md`. The shaders
  have still not run on Windows.)
