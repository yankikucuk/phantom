# Terrain and the map format

## How terrain looks

The terrain is a height field. Materials such as sand, rock, resource
fields and sand ridges are painted onto it with weights, and the graphics card
blends them, using noise to make the transitions look natural. Roads,
tracks and craters are decals that are drawn on top. StarCraft II,
Company of Heroes and Age of Empires IV use the same approach. The same
data can later feed a three-dimensional terrain mesh.

## Logic and appearance are separate

The simulation reads only the logic layer and the heights. The
appearance of the terrain can therefore change completely without
changing how the game plays.

## The contents of `terrain.bin`

The `terrain.bin` file inside a map package is divided into sections and
compressed.

The header gives the size of the map in cells, the size of one cell, the
format version and the name of the terrain set that the map uses.

The logic section stores, for every cell, its terrain class, such as
sand, rock, cliff or water, whether something can be built on it and how
many resources it holds at the start. Which movement class may cross
which terrain class is defined in Lua, as the route finding decision
describes.

The height section stores a fixed-point height at every corner of every
cell, and the slope is calculated from these heights.

The material section stores the blend weights. They are finer than the
cells, and each map chooses whether it uses four by four or two by two
weights per cell.

The decal section lists roads, tracks and lasting craters, and the prop
section lists decorative objects such as rock formations, wrecks and
plants, which have no effect on the game.

The renderer is the only part of the engine that reads the material,
decal and prop sections.

## Terrain sets

A terrain set is defined in Lua. It lists its materials, their textures
and normal maps, and the terrain class that each material stands for.
Maps in other settings, such as forests, snow or cities, therefore need
no change to the engine.

## Changing terrain

When resources run out or a new crater appears, the engine updates the
layer concerned, and the renderer shows the change.

## Size and units

A map can be at most 1024 by 1024 cells, and each map chooses its own
size within that limit. (The tenth milestone set the largest supported
map at 512 by 512 cells, which the map loader enforces; see
tenthMilestoneSimulation.md.)

One world unit equals one cell. With this choice, Q16.16 positions can
describe maps of up to 32,768 cells in each direction, with a precision
of one sixty-five-thousandth of a cell. If a world unit were a pixel,
a large map with 32-pixel cells would overflow. Intermediate results,
such as squared distances, are calculated with 64-bit integers.

On a map of 1024 by 1024 cells, the logic layer needs about 6 MB and the
heights need about 4 MB. The blend weights need 64 MB for every four
materials at four by four weights per cell, but only 16 MB at two by two.
Very large maps therefore use the coarser setting.

## Alternatives we rejected

Tile sets look rigid and repetitive, they need a separate tile for every
transition, and they do not carry over to three dimensions. A single
painted picture per map produces very large files, makes it hard to
show changes, and is unsuitable for mods.
