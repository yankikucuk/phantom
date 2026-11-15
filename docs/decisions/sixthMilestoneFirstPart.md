# Decisions of the first part of the sixth milestone

## Context

The sixth milestone brings the map editor. The owner decided that it is a
program of its own, `phantomEdit`, written in C, that shows a map through
the engine's own renderer, camera and panels, so a map looks in the editor
exactly as in a game, in both views. Everything that changes a map, the
brushes, placing, the history and saving, lives in a library that needs
no window, so tests drive it directly. The first part covers terrain
classes, material weights, resource fields, units and buildings, players,
the map's title, named areas for missions, the `.phx` package and undo and
redo. Heights, decals and props follow in the second part.

## Decision

### The package

Maps are saved as `.phx` files, zip archives as `fileFormats.md` decided,
written with miniz, a single C file under the MIT licence. A package holds
`map.lua` with the description (title, size, terrain set, players, units
and named areas), `terrain.bin` with the cells, and `mission.lua` when the
map is a mission. `terrain.bin` starts with the tag `PHTB` and a version,
then the size and the weight samples per cell, and holds sections of
terrain classes, resource types and amounts (sparse), corner heights and
painted material weights. Classes and resources are stored with their
names and found again by name on loading, so definitions that list them in
another order still read the map right; a section the reader does not know
is skipped. The archive carries no file times and compresses every entry
the same way, so a map always gives the same bytes. `mapPackage.c`
describes the layout in full.

Folder maps stay loadable for development, but a package beside a folder
wins. `phantomEdit --convert <map> <file.phx>` turns a folder into a
package, and the test game's three maps are kept as packages; a test per
map converts its folder again and compares the bytes, so a folder changed
without its package fails the tests.

### Named areas

A map names rectangles of cells, such as the pass of the foothold, that
missions reach by name with `world.area(name)` and
`mission.watchArea(name)`, so a script never holds coordinates that the
map's author might move. A named point is an area of one cell. Areas live
in the description, at most 64 per map.

### The editing library

`src/editor` holds the document of an open map. It knows nothing of
windows; its places are in cells as floating point numbers, because the
editor lies outside the simulation, while the map keeps its fixed-point
values.

- **Material brush.** A round brush moves each weight sample toward the
  material, fully in the middle and fading to nothing at the edge, twice
  as fast as the strength alone so that a strength of one covers the
  middle at once. The other materials shrink in proportion, so the weights
  of every sample add up to full. When the class follows the paint, which
  is the default, every touched cell takes the terrain class of its
  strongest material, as the terrain set maps materials to classes.
- **Class brush.** It sets the terrain class of the cells whose middle
  lies inside the brush and leaves their look alone, for the logic layer
  that the owner wanted paintable on its own.
- **Resource brush.** It fills cells with an amount of a resource, or
  empties them, and keeps to the limit of 16384 resource cells per map.
  (Since the tenth milestone every cell may hold resources.)
- **Placing.** Units and buildings are placed for a player with a facing;
  a building's footprint snaps to whole cells, and nothing is placed where
  it would not fit inside the map. The nearest unit within reach can be
  removed.
- **Description.** Areas, the title and the players are changed through
  the document, and removing the last player removes its units too.

### The history

Undo works per brush stroke, from the button going down to it coming up.
The first time a stroke touches a tile of 16 by 16 cells, the tile's
classes, resources and weights are copied; when the stroke ends, the tile
is copied again, and tiles that came out unchanged are dropped. A change of
the description keeps the description before and after. Undo and redo copy
those states back, so even the largest map costs the history only what
was painted. The history is capped at 256 MB and forgets its oldest steps
beyond it, keeping at least the newest. A new step after an undo drops the
steps that could have been redone.

The document also gathers the rectangle of cells that changed, which the
editor uploads again to the graphics card: only that region of the weight
texture is sent, and a test checks that a renderer refreshed this way
draws exactly the frame of a renderer made afresh.

### The program

`phantomEdit` draws the map with the game's renderer, from a snapshot
that the editor fills from the map's units and fields, since no simulation
runs. The tool panel on the right is built from widgets that the panel
interface gained: buttons, sliders, one-line text fields and scrolling
lists, drawn as panel items and tested without a window. The platform
gained the mouse wheel, typed text, the keys of text fields and shortcuts,
and the system's own file dialogs through SDL3, which answer
asynchronously while the editor keeps drawing. No C++ library, Dear ImGui
or Electron is used, as the owner decided.

The shortcut key, Command on macOS and Control elsewhere, with Z, Shift Z
or Y, S, Shift S, O and N undoes, redoes, saves, saves as, opens and starts
a new map; the keys are read by their place on the keyboard, so undo stays
under the same finger in every layout. Closing the window, opening or
starting a new map with unsaved changes asks for a second try rather than
a dialog. A text field of the panel, such as the title or a player's name,
changes the map once it lets go of the keyboard, so typing a name makes one
step of the history rather than one per letter. Saving keeps the mission's
script of the map it was opened with.

The wheel zooms toward the mouse, from a quarter to twice the game's
scale, which the camera gained for that; Shift with the wheel sizes the
brush. The renderer already picks the level of the sprite sheets by the
scale, so units stay sharp. C, or the button of the Class tool, tints
every cell in view by its terrain class under the fields and units, the
optional overlay of the logic layer that the owner asked for; the tints
come from a fixed palette of eight colours.

### Heights

Height editing opens the second part. Until now the simulation kept every
entity at height zero and no map had heights. The grid now holds the
corner heights of the map, and `terrainHeightAt` blends the four corners
of a cell in fixed point, so the simulation, the editor and the renderer
agree on the ground. A spawned entity takes the height of its place, and
moving entities follow the ground after each tick's movement. Heights do
not yet change speed or sight; how slopes should play is a question for
later. On flat maps every height stays zero, so replays and hashes are
unchanged.

The Height tool raises, lowers, smooths and flattens the corners with a
soft round brush, and flattening brings the ground to the height where
the stroke began. A held height brush keeps working twenty times a
second; paints are applied as the mouse moves. Heights stay within 32
world units of zero. The history's tiles keep their corners too: each
corner belongs to the tile of the cell to its north-east, the corners on
the map's far edges to the last tiles, so undo restores every corner.
Only the changed corners are uploaded to the mesh again.

Picking follows the heights: the camera steps from the flat answer
toward the ground under the mouse, so clicks in the game and brushes in
the editor land where the pointer shows. The marks on the ground (fields,
placement, frames, class tints, placeholders and markers) are drawn on
the heights as well.

The owner then asked for the ground to be shaded by its slope before the
decals and props. The terrain shader finds the slope from how the world
position changes between neighbouring pixels, so the mesh carries no
normals, and lights it from the north-west and above. Flat ground keeps
exactly its colours; each triangle is lit evenly, which gives hills a
faceted look until the mesh carries smooth normals.

### Decals and props

The owner decided how decals and props are built on top of `terrain.md`,
which already settled that decals are roads, tracks and craters on the
ground and props are decorative objects without effect on the game.

- **Decals.** A terrain set lists its decals in a `decals` table: a name, a
  PNG with transparency inside the game folder, and a width and length in
  cells. A decal on a map is a rectangle with a place, an angle and a
  scale, drawn over the terrain in the order of the map's list and cut
  into pieces of about a cell so it lies on hills. The editor lays single
  decals, or a road while the mouse is dragged: each time the mouse is a
  piece's length from the last piece's end, the next piece is laid,
  turned along the way, and the whole road undoes as one step, because
  changes to the description during a stroke now join its step. Splines
  are left for later. PNG files store colours apart from their alpha, so
  decal images are premultiplied when they load, as the sprite pages are;
  a test checks that a road's soft edge does not glow. The test decals,
  a road, a crater and tracks, are drawn by `tools/terrain/makeTestDecals.py`.
- **Props.** A game lists its props in `props.lua`: a name, the sprite that
  phantomArt renders from a model, and a radius in cells. phantomArt renders
  the sprites of props as it does those of entity types. The renderer sorts
  props by depth with the entities, so units pass in front of and behind
  them, and draws a grey disc for a prop whose sprite is missing. The test
  props are a rock formation in eight facings and a wreck in sixteen.
  Props have no effect on the game: a prop that should block the way needs
  the cliff class painted under it.
- **Storage.** `terrain.bin` gains the sections DECA and PROP, written only
  when a map has decals or props, so older packages keep their bytes. Each
  stores the names of its kinds, then every decal or prop with its kind,
  place, angle and scale. The renderer matches decal kinds to the terrain
  set and prop kinds to the game by name, and skips kinds it lacks.
- Craters made during play by the simulation's events wait until after
  multiplayer.

## Postponed

- Splines for roads. (Done in the tenth milestone: roads follow
  centripetal Catmull-Rom curves; `tenthMilestoneDrawing.md`.)
- Smooth shading of hills through normals in the mesh. (Done in the tenth
  milestone.)

- Effects of slopes on movement and sight. (Sight followed; see
  `docs/decisions/fogOfWar.md`. Movement followed in the ninth milestone,
  B5.)
- Craters that the simulation's events lay during play. (Done in the
  renderer; see `docs/decisions/projectiles.md`.)
