# Sprites rendered from 3D models, and the two camera views

## Camera views

Phantom supports two camera views, and both are treated as first-class.
In the front view, the camera faces north and looks down at an angle, so
the grid appears as squares on the screen. In the isometric view, the
camera is also turned by 45 degrees, so the grid appears as diamonds.
Each game chooses its view in its definitions, together with the angle
at which the camera looks down, for example 30 or 45 degrees. The first
game uses the front view.

Supporting a view means that it works everywhere it matters. This covers
the terrain renderer, picking a point with the mouse, the footprint
shown while a building is being placed, the map editor, the sprite
render recipes and the tests.

The front view keeps the classic look of the genre. The ground is shown
without foreshortening, so every cell is a square on the screen, while
the sprites are rendered from the angle at which the camera looks down.
A true orthographic camera would show the cells as flat rectangles, which
would match the sprites exactly. We accept the small inconsistency of
the classic look because it is familiar and keeps the grid easy to read.
The isometric view keeps its foreshortened ground, which at a camera
angle of 30 degrees gives the classic diamonds that are twice as wide as
they are tall.

## From Blender to the game

Every unit and building has a model in Blender and a render recipe
written in Lua. The recipe states how many directions the object is
rendered in, which animations it has, how many frames each animation
contains and which parts turn on their own, such as a turret.

The engine's tool runs Blender without a window and renders every
direction and every frame with the same orthographic camera, matched to
the game's view and angle, and the same fixed light. Every unit
therefore looks consistent with every other unit.

Each rendered frame produces several layers. The colour layer contains
the frame with its main lighting and soft edges. The team colour mask
comes from a dedicated material in Blender, so it is exact. The shadow
is a layer of its own and is cast onto the ground according to the
terrain height. A normal map allows dynamic lighting later, and an
emissive layer holds lamps and muzzle flashes.

Each definition chooses how many directions it is rendered in. We
propose 32 directions for vehicles and 16 for infantry, while buildings
need only one. A turret and the hull it sits on are separate sprites, so
the turret can turn by its own angle.

There is no zoom, and the largest pixel scale is four. Sprites are
therefore rendered at four times their base size, and smaller scales use
reduced versions known as mip levels. Each game sets how many pixels a
cell has at a scale of one.

The packaging tool collects the frames into texture atlases, compresses
them in the BC7 format and writes an index that gives each frame's
anchor point, selection bounds, direction and number. The anchor point
comes from the origin of the model and the selection bounds come from
its bounding box. Models that have not changed are not rendered again.

## Consequences

The same Blender models can later be used by a three-dimensional
renderer, and only the rendering and packaging steps will change. Both
camera views must keep working at all times, so the tests cover both of
them.
