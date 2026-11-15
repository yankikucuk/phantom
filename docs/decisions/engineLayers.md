# The layers of the engine

## Context

The engine was built for real-time strategy games of any kind, with the
first game's content kept as data and scripts. Its libraries were already
separate, but the parts that should serve any game, such as drawing,
scripting, loading data and the network, reached into the simulation of
the strategy games, so nothing stopped the genre from leaking into the
core. The owner decided that the line between the core services, the
strategy toolkit and the content of a game is drawn now and kept, and
left the details to be decided along these rules.

## Decision

### Four layers of code and one of content

| Layer | Folder | Holds | Knows of |
|---|---|---|---|
| Engine | `src/engine/` | Core services that serve any game: the platform, deterministic numbers and memory, the Lua host, loading data, packages, the terrain's ground and look, drawing primitives, fonts, the camera, sound, video, saved-game files and interface widgets | Nothing above it |
| Network | `src/network/` | The transport, the messages, the lockstep and the relay of multiplayer games; the commands they carry are opaque bytes | The engine |
| Strategy | `src/strategy/` | The toolkit of real-time strategy games: the simulation with its entities and systems, the definitions and maps, missions and computer opponents, matches, replays, multiplayer games, the strategy interface and scene, the map editor and the sprite pipeline | The engine and the network |
| Public interface | `src/api/` and `include/phantom/` | The shared library that games link and its public headers, as `engineSdk.md` decides | Everything below |
| Programs | `src/programs/` | The executables, which tie the layers together: `phantom`, `phantomEdit`, `phantomArt` and `phantomPack` | Everything |
| Content | `games/<name>/` | A game's definitions, scripts, maps, art and sound, as data | Nothing in C |

Games later moved out of this repository into their own projects, which
use only the public interface (`engineSdk.md`).

A layer depends only on the layers before it in the table. The network
sits apart from the strategy toolkit so that the same lockstep and relay
can serve another simulation, or run as a dedicated server, without the
toolkit.

### What the engine serves

The engine serves real-time strategy games of every kind, not other
genres. There is no general entity-component system in the engine: the
strategy toolkit keeps its fixed set of components and systems in C, and a
game turns them on and off through its definitions. A game adds
components and systems of its own in C, as `engineSdk.md` describes;
systems written in Lua are left for mods. Names such as unit, harvester, ore or power must
not appear in the engine; they belong to the toolkit, and the concrete
ones, such as ore and power plant, only to a game's content.

### Includes and libraries

Headers are included with their layer, such as
`"engine/core/fixedPoint.h"` or `"strategy/simulation/world.h"`, so every
include shows which layer it reaches. Each layer's libraries link only the
libraries of the layers below, and each layer has its own `CMakeLists.txt`.
The `layerCheck` test reads every source file and fails when a file
includes a header of a layer above its own, or lies outside every layer;
its twin runs the check on a fixture that breaks the rule and passes only
when the check fails. No include is excused.

### Separating the mixed parts

- **Definitions.** The view and the fonts of a game are engine
  definitions, which the strategy definitions include. The capacities of
  names and paths belong to the engine.
- **Terrain.** The terrain set, the material weights, the heights and the
  props are engine parts. The terrain set names the class of every
  material, and the engine resolves those names against a list that the
  toolkit passes in, so it never sees what a class means.
- **Drawing.** The engine holds the drawing primitives: the camera, the
  sprite batch, atlases, sprite sheets and their frame index, fonts, and
  the items of panels, of which it knows boxes, texts and videos; a
  toolkit numbers its own kinds of items from `PANEL_FIRST_TOOLKIT_KIND`,
  as the strategy toolkit does for its icons and minimap. The engine's
  ground renderer, `engine/render/groundRenderer.c`, uploads the terrain
  with its blended materials and keeps it fresh after editing, lays the
  terrain set's decals on the hills, and gives every cell a colour for
  minimaps. The engine's panel renderer, `engine/render/panelRenderer.c`,
  owns the fonts and their glyph atlas and draws boxes, texts and videos,
  answering that it does not know a toolkit's kinds. Both were moved out
  of the scene renderer after the rest of the layering. The scene
  renderer, which draws what stands on the ground, the fog of war, the
  marks, the icons and the minimap, is the toolkit's, and draws through
  the two.
- **Scripts.** The Lua host and its sandbox are the engine's; the mission
  and opponent interfaces are the toolkit's.
- **Interface.** Widgets, the panel builder and the video panel are the
  engine's; the selection, the sidebar, placing buildings, the mission
  panel and the lobby panel are the toolkit's.
- **Network.** The messages carry each turn's commands as bytes that the
  toolkit writes and reads, in an envelope of the player and the sender's
  sequence, so the network never includes the simulation; the relay still
  stamps the player and orders the turn. The protocol's version rose to 5.
  In a multiplayer game the interface puts the local player's orders into
  the match's outbox, and the toolkit's multiplayer step encodes them into
  the lockstep's outbox and decodes the relay's turns into the match's
  queue.

## Postponed

- Systems and components written in Lua, which mods would use
  (`engineSdk.md`). (Done as the Lua behaviours of mods; see
  `engineSdk.md`.)
- A dedicated server program built from the network layer alone. It came
  instead as a mode of every game's program (`--server`), since the
  definitions every player must share include the game's own code.
