# Decisions of the first part of the fourth milestone

## Context

The fourth milestone adds production, the economy, buildings and Lua
missions. Its first part builds the economy and production: resources in
the cells of a map, harvesters and refineries, factories with queues, a
tech tree, the placement of buildings, selling, repairing, power, and a
sidebar on the right side of the window from which the player builds.
The owner decided four things before the work began. The production
interface is a sidebar on the right, as in classic strategy games. A new
building may only be placed near the existing buildings of its owner, at
a distance that each game sets in Lua. The first game has power, and too
little power slows production by a rule that its definitions describe.
Everything that belongs to one game, the resource types, power, the tech
tree and the placement rules, is defined in Lua, so the engine stays
general. This document records the smaller choices that the work needed,
the measurements and the parts that were left for later.

## Decision

### Resources and rules in the definitions

A game lists its resource types in the global table `resources`, at most
four, each with a name, the stock that every player starts with and a
colour that only the renderer reads. The global table `rules` gives the
placement distance in cells, the share of the cost that selling returns,
the speed and cost of repairs and the speed of production while a player
lacks power. Every game must give its rules, so no number of the economy
is hidden in the engine. The test game keeps them in
`definitions/resources.lua` and `definitions/rules.lua`.

A terrain class is buildable only when it says `buildable = true`. Amounts
of resources and costs are whole units, and a player's stock is a 32-bit
count per resource that saturates at two billion. Rates that a harvester
gathers or unloads per second become fixed-point rates per tick, so a rate
of 50 units per second at 30 ticks per second gathers exactly 50 units in
30 ticks.

### Components and the build table

Three components join the entity model: `harvester` names the resource it
gathers, its capacity and its rates, `refinery` lists the resources it
accepts, and `factory` gives the length of its queue, at most eight. A
building adds `power`, positive when it makes power and negative when it
uses it, and may name a `freeUnit` that appears beside it once it is
placed, which is how the refinery brings its harvester. Anything that can
be built has a `build` table with its cost per resource, its time in
seconds, the factories that produce it (`producedBy`) and the buildings
its owner must have first (`requires`). The construction yard is the
factory of the buildings. A type with a build table but no producer, like
the construction yard itself, cannot be produced, but its cost tells what
selling and repairing it are worth. Producers, prerequisites and free
units name other types, which may come later in the files, so the loader
resolves those names in a second pass once every type has been read. Sets
of entity types are 64-bit masks, one bit per type, which the limit of 64
types allows. A `label` names a type on the sidebar's buttons.

### Resources in the map

A map gives its fields in a resource layer with the same rows as its cell
layer: a dot is a cell without resources, and a legend tells the resource
and the starting amount of every other character. This stands in for the
resource column of the logic section that `terrain.md` reserves in
`terrain.bin`. A cell holds at most 65535 units, and a map has at most
16384 cells with resources, so the world keeps its fields in a list of
fixed capacity, in the order of their cells, with the type and the amount
left of each. The snapshot copies the amounts, so the renderer and the
interface see a field shrink, and the map's list of field cells tells them
which cell each amount belongs to.

### Harvesting

A harvester runs a round of six states: idle, seeking, driving to a field,
gathering, driving to a refinery and unloading. It looks for the field of
its resource nearest to a search point, by walking the list of fields,
which happens only when it changes its task, never on every tick. It drives
there with the ordinary route finding and gathers from a field whose centre
lies within one and a half cells. When it is full, or when no field is
left, it drives to the cell beside the nearest refinery of its owner that
accepts its resource, unloads, which credits the owner, and returns to the
field nearest to the last one. A harvester that finishes a task starts the
next one in the same tick. When it finds nothing to do, or cannot reach
its field or its refinery, it waits two seconds before it looks again, so
it never searches in circles. Several harvesters may share a field; the
avoidance pushes them apart.

The engine's generic command `COMMAND_USE_ABILITY` carries the harvest
ability, `ABILITY_HARVEST`, as `inputAndCommands.md` asks, so harvesting
needs no command of its own. Ability numbers name behaviours of the engine,
and an entity has an ability when its definition gives it the component
behind it. A harvester that its player moves stops harvesting until it is
told to harvest again; a new harvester sets out on its own.

### Commands

Every command gained a 16-bit parameter, which names the entity type to
produce, cancel or place, or the ability to use. The binary form therefore
grew from 30 to 32 bytes, and replays moved to the second format version.
The new commands are produce, cancel, place, sell, repair, rally and use
ability. Produce, cancel and place name exactly one factory, and a command
that names more is ignored. The simulation checks every command: produce
needs a factory that is among the type's producers, the prerequisites and
room in the queue; cancel needs an order of the type in the queue; place
needs a finished building of the type at the head of the queue and a place
that the rules allow; sell and repair keep only the player's buildings
that have a build table; rally keeps only factories; and an ability must be
known. The commands check prerequisites against the buildings that stand
at the start of the tick.

### Production

Each factory works through its own queue. The order at its head advances
by 1024 steps per tick at full speed, and the cost is paid in steps as it
advances, as in classic games: on every tick the paid amount of each
resource is raised to the cost times the progress divided by the whole,
in 64-bit integers, so the total paid is exactly the cost. An order stops
on a tick on which its owner cannot pay the next step, and while a
prerequisite is missing, for example because the power plant that the
barracks need was destroyed. Cancelling the order at the head returns all
it has paid, which is the whole cost once it is finished; the orders behind
it have paid nothing. Selling a factory returns what its head has paid on
top of the sell share.

While a player's buildings use more power than they make, every factory of
that player advances at the shortage speed of the rules, half of the full
speed in the test game. Production is the only thing that power slows in
this part.

A finished unit appears in the free cell, within two rings around the
factory, that its movement class can enter and that lies nearest to the
rally point, or nearest to a point south of the factory when it has none.
It then drives to the rally point. A finished unit that finds no free cell
waits for one. A finished building waits at the head of the queue until it
is placed or cancelled.

### Buildings

A building fits where every cell of its footprint lies on the map, is
buildable, holds no resources and is free of buildings and units, and
where the footprint lies within the placement distance of a building of
the same player. The distance counts the cells between the two footprints
along the axis on which they lie farthest apart, so neighbours that touch
are zero apart; the test game allows two cells. A placed building covers
its cells and marks the route finding clusters that it touches, which are
rebuilt before the next search, as before.

Selling removes a building at once and returns the sell share of its cost.
A repair restores the repair speed's share of the maximum health on every
tick, and pays for each step its exact share of the repair share of the
building's cost, so a building at half health costs half of that share to
repair. A repair pauses while its owner cannot pay, ends once the building
is whole, and the repair command stops a running repair. Buildings could
already take damage and be destroyed.

### Determinism

The economy uses no floating point and allocates nothing during a tick:
the fields, the harvesters, the factories and the repairs live in arrays
that the world takes from its arena when it is created. The systems run in
the order of `entityModel.md`: commands, route finding, movement,
separation, weapons, damage, harvesting, factories and the final clean-up.
The state hash covers every harvester, factory and repair, the stock of
every player and the amount left in every field.

### The sidebar

The sidebar is 240 pixels wide on the right of the window, and the map
fills the rest: the camera's view is the map area, the terrain is drawn
into it through a viewport, and the sidebar covers whatever of the quads
reaches beyond it. From the top down it shows the stock of every resource,
the power that the player's buildings use and make with a bar that turns
red on a shortage, two tabs for buildings and units, a button for every
type that some factory produces, and two buttons that sell and repair the
selected buildings. A button shows the type's icon, its label, the progress
of the order at the head of a factory as a veil that shrinks from the top
and a bar, the number of queued orders, and "READY" for a building that
waits to be placed. A type whose prerequisites or factory are missing is
dimmed and cannot be queued. A type that the player cannot afford whole is
shown a little darker but can still be queued, because the cost is paid in
steps and production simply waits for the money.

A left click on a button queues the type in the factory with the shortest
queue that has room; a right click cancels the last order of the type. A
left click on a finished building starts placing it: its footprint follows
the mouse, cell by cell, green where it fits and red where it does not, in
both views, and a left click places it. A right click or Escape stops
placing. A right click on the ground sends selected harvesters to harvest
when the ground holds resources, moves the other units and sets the rally
point of selected factories, which shows as a line while the factory is
selected. The interface follows the simulation's rules for the preview
from the snapshot and the map, but the simulation remains the judge of
every command.

The sidebar is laid out by the interface, which describes it as a list of
boxes, texts and icons; the renderer draws such a panel without knowing
what it means. Icons come from the first frame of a sprite's facing toward
the south-east, fitted into the button, or from the placeholder shape of a
type without a sprite. A headless frame dump now carries the sidebar on its
right.

### Text

Nothing drew text before. The engine now has a bitmap font of its own,
`src/render/bitmapFont.c`: capital letters, digits and a few signs on a
grid of five by seven pixels, drawn for the engine and written into its
source as numbers, so it needs no file, no library and no licence beyond
the project's own. Small letters are drawn as capitals. Text is drawn as
one rectangle per run of lit pixels in a row, so it stays sharp at every
whole pixel size. This needs no new dependency; a real font with
proportional letters and other alphabets would, and remains the owner's
decision.

### Test content

The test game gains a construction yard, a power plant, a refinery whose
free unit is a harvester, a barracks for infantry and a vehicle factory
for the scout, the tank and the harvester, all drawn as placeholder
shapes. The outpost and the units gained build tables. The crossing gives
each side a construction yard, a refinery and a harvester behind its army,
two fields of ore on its own side and a rich field in the middle of the
pass. The skirmish has two fields at its edges and a refinery with its
harvester for each side, so its whole economy fits in the window. The starting units of
the crossing keep their numbers, because the new ones come last.

## Measurements

These figures were measured on the development Mac with the default
preset; other machines will differ.

| Measurement | Result |
|---|---|
| Crowd test before this part, 524 units on the crossing | 0.58 ms per tick on average, 1.6 ms at most |
| Crowd test now, 534 units with both harvesters at work | 0.66 ms per tick on average, 1.7 ms at most |
| Headless crossing, 9000 ticks with harvesting, loading included | 0.87 to 0.92 seconds |
| Leak check of a headless run without a dump | no leaks |

The economy adds about 0.08 ms to a tick of the crowd test, for ten more
entities and the harvest and factory systems, which walk the entity slots
a few times per tick. A headless run that draws a frame shows about 415
small leaks in the system's XPC connections, as many as before this part,
so they belong to the operating system and not to the engine.

## Consequences

Players can now harvest, produce, place, sell and repair, and the scripted
game of the determinism and replay tests does all of that. These parts were
left for later:

- Power only slows production. Defences that stop without power and power
  plants that make less when damaged are not modelled. (Defences that stop
  without power came in the second part; damaged power plants make less
  since the tenth milestone, when a game turns it on; see
  tenthMilestoneSimulation.md.)
- Harvesters do not spread over the cells of a field, and a field is found
  by walking the whole list of fields, which is fast for 16384 fields but
  would need a spatial index for larger ones. (Harvesters spread since the
  ninth milestone, B3; the spatial index came in the tenth milestone,
  tenthMilestoneSimulation.md.)
- Fields do not grow back, and a map holds at most 16384 cells with
  resources. (Fields regrow since the ninth milestone, B3; since the tenth
  milestone every cell of a map may hold resources.)
- The interface queues in the factory with the shortest queue rather than
  a primary factory that the player chooses, and it has no keyboard
  shortcuts for the sidebar. (The primary factory came in the second part,
  the sidebar's keys in the ninth milestone, C3.)
- The sidebar does not scroll, so a game with more buttons than fit in the
  window shows only the first ones, and it has no tooltips. (Done in the
  ninth milestone, C3.)
- Selling and placing have no animation; a building appears and vanishes
  at once. (Done in the ninth milestone, C4.)
- Lua missions, the second half of the milestone, are still to come.
  (Done in the second part.)
