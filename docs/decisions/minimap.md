# The minimap

## Context

The fourth milestone left the minimap out, because there was nothing to
show on it before the sight system existed. With the fog of war in place,
the owner put the minimap first in the work that followed the second part
of the seventh milestone, and decided what it shows and how it answers
the mouse.

## Decision

### Where it is

The minimap sits at the top of the sidebar, above the stock. The whole
map is fitted into the square inside the sidebar's margins, keeping its
proportions, so a wide map leaves bands above and below. The sidebar's
layout therefore needs the map's size, and the stock and the buttons
start below the minimap. The minimap is always shown; a building that
must stand before it works, such as a radar, is left for later.

### What it shows

- **The ground.** When the renderer uploads the terrain, it gives every
  cell the colours of the terrain set's materials, each the average of
  its texture, mixed by the material weights at the cell's middle. The
  picture is one pixel per cell, kept in memory and uploaded as a small
  texture, with the map's north at the top, as the front view shows it.
- **The resource fields.** Cells that still hold a resource are painted
  in the resource's colour, so a field that is mined out disappears.
- **The fog of war.** From the local player's view, cells never seen are
  black and cells seen before are drawn at half their brightness, as on
  the map. Fields are shown only where the player has explored.
- **The entities.** Every entity the player may see is a square in its
  owner's colour: a building as wide as its footprint, a unit a cell and
  a half, and neither smaller than a few pixels. The same rule as on the
  map decides what is seen, so enemies out of sight are hidden.
- **The camera's frame.** The four corners of the view are picked on the
  ground, held to the map's edges and joined by white lines. In the
  isometric view the frame is therefore a diamond, which is what the
  camera shows of the map.

The picture is painted again once per tick of the simulation, not once
per frame, because nothing it shows changes between ticks.

### What the mouse does

- A left press on the minimap centres the camera on the place under the
  mouse. While the button stays down, the camera follows the mouse, even
  when it leaves the minimap, held to the map's edges, and no selection
  box starts on the map.
- A right press orders the selection to the place, as a right click on
  open ground does: harvesters harvest a field there, units move there
  and factories set their rally point there. The camera stays where it
  is.
- While a building is being placed, the minimap does not answer.

### Tests

`renderTest` draws the minimap offscreen and checks the ground, the
cliff's dark rock, the owners' colours, the camera's frame along the
top edge, the black of an unexplored map with the enemy hidden and the
dimmed ground of an explored one. `sidebarTest` presses, drags and
releases the mouse on the minimap in both views and checks the camera's
centre, and checks that a right press queues a move to the place.

## The building that provides the minimap

Added later, as the owner decided (decision 55 of the project's rules):
the toolkit gives a generic capability, and the game's data decides which
building carries it. A building type whose definition holds
`minimapProvider = {}` provides the minimap. Once a game has such a type,
a player has the minimap only while owning a providing building that
stands and operates; a provider that needs power stops with the rest of
the player's powered buildings when power runs short. A game without
such a type keeps the minimap always on, as before. The word radar, the
building, its cost and its place in the tech tree belong to the game.

The simulation does not change: `worldPublish` writes into the snapshot
whether each player has the minimap, the sidebar draws a dark box in its
place without it, and presses on it are ignored. The capability joins the
definitions hash only in games that use it. `economyTest`,
`gameComponentTest` and `sidebarTest` cover the rule.

## Postponed

- Signals on the minimap where the player is attacked. (Done in the ninth
  milestone, C5.)
- Drawing the minimap's ground with the heights' shading.
