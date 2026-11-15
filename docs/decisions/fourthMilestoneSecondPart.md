# Decisions of the second part of the fourth milestone

## Context

The second part of the fourth milestone adds Lua missions, and with them
the pieces that a mission needs on the screen and in the economy. The
owner decided four things before the work began. Text is drawn from real
fonts through stb_truetype, in Chakra Petch for the interface's text and
Oxanium for headings and numbers, both from Google Fonts under the SIL Open
Font License, with the roles of the fonts written in Lua. The player
designates a primary factory per kind of production with a command, and
the orders of that kind go to it, falling back to the old choice when no
primary factory is set or it is gone. Each building definition says in
Lua whether it needs power, and such buildings stop while their owner is
short of power. Mission scripts follow `luaScripting.md`: they run
sandboxed and deterministic inside the simulation, react to events, ask
about the world, act on it and keep their state in `mission.state`. This
document records the smaller choices that the work needed, the
measurements and the parts that were left for later.

## Decision

### Text

stb_truetype 1.28 is vendored in `vendor/stb`, pinned to a commit of its
repository and described in `vendor/README.md`. Its implementation is
compiled once by `vendor/stb/truetype.c` into a small static library, and
only `src/engine/render/fonts.c` includes its header.

A game names its fonts in `game.lua`, in the table `fonts`, with one entry
per role: `text` for labels, buttons, tooltips, messages and the text of
missions, and `heading` for headings and numbers such as the stock, the
power and titles. Each entry gives a TrueType file inside the game folder,
its size in window pixels per em and the smallest size to which the
interface may shrink a text. A role without an entry uses the other role's
font, and a game without fonts draws no text but still runs. The loader
refuses a font path that is absolute or climbs out of the game folder. The
fonts only change how the game looks, so they stay out of the definitions
hash.

The fonts belong to the test game, in `games/proving/assets/fonts`, and
not to the engine, because the choice of typeface is part of a game's
look, like its textures and sprites, and another game brings its own. Each
font's licence lies beside it, and `credits.md` there records the sources
and checksums. Chakra Petch is used in its SemiBold cut, which stays
readable at the small sizes of the sidebar. Google Fonts publishes Oxanium
only as a variable font whose default instance is ExtraLight, and
stb_truetype always draws a variable font in its default instance, so the
static SemiBold file comes from the family's own repository at the commit
that Google Fonts names as its source. The licence text is the same.

`src/engine/render/fonts.c` measures, fits, wraps and rasterises. Measures are in
window coordinates, from the font's own advances and kerning, so the
layout is the same on every display. The glyphs are rasterised into one
atlas at the display's pixel density, two pixels per window unit on a
Retina screen, and every glyph is placed on a whole pixel of the display,
so text is sharp. The atlas holds the printable characters of Basic Latin,
Latin-1 and Latin Extended-A, which include every Turkish letter, and a
few signs such as dashes, quotes and the ellipsis; any other character is
drawn as a question mark. (The ninth milestone added shaped text, fallback
fonts and right-to-left reading for every other character; see
`ninthMilestone.md`, F4.) Sizes are rasterised when the interface first
uses them, and the atlas is rasterised again only for a new size or a new
density, never on an ordinary frame. Texts are UTF-8, decoded by
`src/engine/render/utf8.c`, which turns every malformed byte into the replacement
character so that decoding always moves on.

The atlas is drawn through the existing sprite batch and shader: its
colours are white with the glyph's coverage as alpha, premultiplied, and a
transparent single-pixel mask keeps the owner's colour out. No new shader
was needed.

A panel item of text now names its font role and size and holds up to 95
bytes of UTF-8 per line. The interface lays out text through
`src/engine/ui/panelBuilder.c`, which centres, fits and wraps. A label is
written at its role's size when it fits, shrunk step by step down to the
smallest size when that fits, and otherwise shortened to end in an
ellipsis, so a cut is always visible. Longer texts break between words; a
word wider than its line keeps a line of its own and is shortened with an
ellipsis rather than overflowing, and a text with more lines than its box
allows ends its last line in an ellipsis. The interface test checks that
every label of the test game fits its sidebar button without shortening.

The bitmap font of the first part is gone. The sidebar now writes mixed
case: "Buildings" and "Units" on its tabs, "Ready" on a finished building,
and "Sell", "Repair" and "Primary" on its action buttons. A resource can
give a `label` for the sidebar, such as "Ore".

### Primary factory

The new command `COMMAND_PRIMARY` makes each named factory the primary
factory of its kind for its owner and takes the mark from the player's
other factories of that kind. A kind is the factory's entity type, so a
player has at most one primary barracks, one primary vehicle factory and
one primary construction yard. The mark lives in the factory component,
enters the state hash and the snapshot, and disappears with its factory,
so a destroyed or sold primary factory leaves its kind without one.

The choice of the factory that takes an order stays in the interface, so
the produce command still names exactly one factory. An order goes to a
primary factory that produces the type and has room in its queue, and
otherwise, as before, to the factory with room that holds the fewest
orders. A full primary queue therefore falls back too. The sidebar's
third action button sends the command for the selected factories, and
the renderer writes "Primary" near the lower edge of the local player's
primary factories.

### Buildings that need power

A building definition may say `needsPower = true`. While its owner's
buildings use more power than they make, such a building does not
operate: its weapon picks no target and fires no shot, and it starts again
on the tick on which the power is back. In the test game the outpost needs
power. Production keeps its own rule, the shortage speed. The snapshot
marks every stopped building, and the renderer draws it darker with the
words "No power" over it.

A radar that enables a minimap was left out. The engine has nothing to
show on a minimap yet, because the sight system does not exist, and
drawing the map into a texture for the sidebar would have grown this part
considerably.

### The mission runtime

A mission is a map whose folder also holds `mission.lua`, as
`fileFormats.md` describes; `phantom --mission name` plays the map of that
name and runs its script. The zip packaging of `.phx` files is still
postponed, so the folder stands in for the package.

The runtime lives in `src/script`, in `mission.c`, `missionApi.c` and
`missionState.c`, because only that folder may use the Lua interface; the
plain status that the interface reads is in `missionStatus.h`, which holds
no Lua types. The script runs in a sandboxed state for the simulation, in
Lua's deterministic mode, with a memory cap of 16 MB and a budget of
500,000 instructions that is refilled on every tick. On the development
Mac a busy loop spends the whole budget in about a millisecond, and a loop
that makes a table on every turn in about three, so a script that never
ends stops long before a tick of 33 milliseconds is over. An error, such as a spent budget or a full
memory, ends only the handler that raised it; the runtime prints the first
eight errors with their tick and counts the rest. Since the budget counts
Lua instructions, a script that runs out of it does so on the same
instruction on every machine.

The sandbox of simulation states became stricter: `setmetatable` refuses
metatables with `__gc` or `__mode`, because finalisers and weak tables act
whenever the collector runs, and that moment depends on the memory layout
of each machine.

The script defines its handlers in the global table `mission`:
`onStart()`, `onTimer(name)`, `onInterval(name)`, `onUnitDestroyed(unit)`,
`onUnitEntersArea(area, unit)` and `onBuildingFinished(unit)`. The
functions of the table `mission` steer the mission: `tick`, `random`,
`startTimer`, `startInterval`, `stopTimer`, `watchArea`, `setTitle`,
`showMessage`, `setObjective`, `completeObjective`, `failObjective`, `win`
and `lose`. The functions of the table `world` ask and act: `unitsInArea`,
`unit`, `buildings`, `resources` and `cell`, and `createUnits`, `move` and
`attack`. The list with every argument heads `src/strategy/mission/missionApi.c`.
Players count from 1, as in `map.lua`; places are whole cells and
durations whole seconds, because a deterministic script has no decimals;
units are tables with their id, type, owner, cell, health and whether
they are buildings. Lists follow the order of the entities' slots.

The simulation records the events of a tick in a list of fixed capacity:
every entity removed at the end of the tick, with whether it was sold, and
every building placed, which is when a building counts as finished. Units
entering an area are found by the runtime, which keeps one bit per entity
slot for each watched area and raises the event only when a unit that was
outside is inside; buildings never enter areas. A slot whose entity was
removed leaves every area, so a new unit in that slot enters anew. A
destroyed unit's event also covers a sold building, which tells the two
apart by `unit.sold`.

### Determinism and replays

The mission runs inside the simulation: the match calls it after every
tick of the world, at the same point on every machine. It handles the
removals and finished buildings in their order, then the units that
entered the areas, in the order of their slots and then of the areas, and
then the due timers and intervals in the order they were started. Its
actions change the world at once. Orders go through `worldApplyCommand`,
which applies the same checks as the commands of a tick, one command per
owner of the named units. New units appear in the free cell nearest to
the given one, searched ring by ring from the inside out. Its random
numbers come from the engine's generator, on a stream of their own.

Because the script acts inside the simulation, a replay needs only the
same script to reproduce a game. Replays moved to their third format
version, whose header records whether the map's mission ran and the hash
of its script; a replay of a mission whose script changed is refused,
like one of a changed map. As soon as the script decides the outcome of
any player, the mission is over, the match runs no more ticks, and the
replay ends there.

### The mission's state

`mission.state` may hold booleans, whole numbers, strings and tables whose
keys are booleans, whole numbers or strings, nested at most 32 deep.
Saved games do not exist yet, so the runtime writes the mission section
that `fileFormats.md` reserves for them: its random numbers, status,
timers and areas, followed by `mission.state` with its keys in sorted
order, so the same state always gives the same bytes. A mission created
from the same script restores the section without starting. The tests
save a running mission halfway, restore it into a second game that has
reached the same tick and require both to continue identically to the
end. A restored table may be laid out differently inside Lua, so a script
that walks `mission.state` with `pairs` should not rely on its order.

### The interface of missions

The mission's title and objectives stand in a box at the top left of the
map area, each objective with a mark that is open, done or failed. Its
messages stand in bands at the bottom, newest last, at most the latest
four, and fade out in their last second. Once the mission is over, a
banner in the middle tells the local player "Mission accomplished" or
"Mission failed", written in the heading font at twice its size. A headless
frame dump shows all of it.

### Test mission

The foothold in `games/proving/maps/foothold` is the test mission. Blue
must lead its army through the pass in the ridge, which completes the
first objective, and destroy the red outpost beyond it, which wins.
Reinforcements arrive after 45 seconds; red tanks raid the blue yard after
75 seconds and every minute after that, and losing the yard loses the
mission. The outpost needs power from a red power plant, so destroying the
plant first silences it. The mission test plays it to a win and to a loss,
and the win is played twice, recorded, played back and restored halfway.

## Measurements

These figures were measured on the development Mac with the default
preset; other machines will differ.

| Measurement | Result |
|---|---|
| Crowd test before this part, 534 units | 0.66 ms per tick on average, 1.7 ms at most |
| Crowd test now | 0.69 to 0.70 ms per tick on average, 1.8 ms at most |
| Headless foothold, 9000 ticks, as a mission | 1.07 to 1.17 seconds, loading included |
| Headless foothold, 9000 ticks, as a plain map | 0.90 to 0.96 seconds, loading included |
| Rasterising six sizes at density 1 | 4.3 ms, an atlas of 2048 by 256 pixels |
| Rasterising six sizes at density 2 | 8.5 ms, an atlas of 2048 by 1024 pixels |
| Measuring a label of eight letters | 0.18 microseconds |
| Spending the whole budget of a tick in a busy loop | about 1 ms, or 3 ms when every turn makes a table |
| The scripted win and loss of the foothold | won on tick 2296, lost on tick 4530 |
| Leak check of headless missions and the new tests | no leaks |

The mission adds at most about 0.02 ms per tick, which includes the
reinforcements and raids it creates; the plain map has neither. A headless
run that draws a frame still shows about 415 small leaks in the system's
XPC connections, as before, so they belong to the operating system.

## Consequences

Games now have real fonts and missions. These parts were left for later:

- Revealing parts of the map, because the sight system and the fog of war
  do not exist yet; the action will join the interface with them. (Done
  with the fog of war: `mission.revealArea`.)
- Voices and videos in missions, which wait for the audio and video of the
  fifth milestone. (Done there: `mission.playSound`, `mission.playVideo`
  and `mission.showVideoPanel`.)
- A radar building and the minimap panel. (Done; see `minimap.md`.)
- Saved games themselves. Only the mission's section exists, written and
  restored by the tests. (Done in the fifth milestone.)
- The `.phx` packages of maps and missions, campaigns, and the generated
  documentation and version number of the Lua interface. (Packages came in
  the sixth milestone, campaigns and the generated reference with the
  interface's version in the ninth, A2 and A3.)
- Missions that create buildings; `world.createUnits` creates units only.
  (Done in the tenth milestone with `world.createBuildings`;
  `tenthMilestoneSimulation.md`.)
- Characters beyond Latin Extended-A, text from right to left and complex
  scripts, and a single-channel atlas, which would take a quarter of the
  eight megabytes that the atlas uses at density 2. (Shaped text, fallback
  fonts and right-to-left reading came in the ninth milestone, F4, and the
  single-channel atlas in the tenth, `tenthMilestoneDrawing.md`.)
- Keyboard shortcuts, tooltips and scrolling for the sidebar, and power
  plants that make less when damaged, which the first part had already
  postponed. (The sidebar's part was done in the ninth milestone, C3, and
  damaged power plants in the tenth, `tenthMilestoneSimulation.md`.)
- A screen for the end of a mission beyond the banner; the game stops and
  the window stays open until it is closed. (Done in the ninth milestone,
  A1.)
