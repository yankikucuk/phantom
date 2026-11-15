# The ninth milestone: from a kit to finished games

## Context

With the engine shipped as a kit, the owner asked for every open item to
be done, groups A to F of the review that followed the eighth milestone,
and for each to be placed where it belongs: the engine's core services,
the network, or the toolkit of strategy games (decision 60 of the
project). The criterion is the one of the radar building: a part belongs
to the core when any game needs it and it names nothing of the genre; to
the toolkit when it is particular to strategy games or works on the
toolkit's systems; to the network when it carries or orders what machines
exchange. This note records what each item became and where it lives.

## A. Finished games

### A1. The front end and the menus over a match

| Part | Layer | Where |
|---|---|---|
| Drawing screens of panels without a map | Engine | `engine/ui/screenRenderer.c` |
| Menu columns, titles, the veil over a game, the settings screen | Engine | `engine/ui/menus.c` |
| The whole keyboard: letters, digits, F1 to F12, Control, Alt, Page Up and Down | Engine | `engine/platform/platform.c` |
| The main menu, skirmish setup, missions, campaigns, saved games, multiplayer | Toolkit | `strategy/application/frontEnd.c` |
| The maps a game can play, with their titles, players and missions | Toolkit | `strategy/data/mapList.c` |
| The game menu (F10) and the screen at the end of a mission | Toolkit | `strategy/application/gameMenu.c` |

A game's program opens on the main menu when its command line names
nothing to play; a command line that names a map, a mission, a saved game,
a replay, a multiplayer game, opponents, a tick limit, a video or a
picture to draw still starts that at once, so tools and tests keep their
way. After every match the player comes back to the menus. The skirmish
screen lists the maps that are no missions, lets every side after the
player's be open or a computer opponent of a difficulty, cycling through
the game's opponents, and turns the fog of war on and off. The saved
games are listed from the player's folder, the newest first, with the
map, the time played and the date. The multiplayer screen hosts on a port
or joins an address under the player's name, into the lobby that already
existed. F10 opens the game menu over a match, which pauses a game played
alone: resume, save, the settings, leave the match, quit. When a mission
ends, a screen tells victory or defeat with the objectives as they ended,
and offers to go on in a campaign after a victory. The front end is
driven frame by frame (`frontEndFrame`), so `frontEndTest` clicks through
it on an offscreen window, and `gameMenuTest` clicks the menus over a
match without fonts or a window.

### A2. Campaigns

Campaigns belong to the toolkit (`strategy/data/campaign.c`). A campaign
is a Lua table in `campaigns/<name>.lua` of the game or of a mod, found
through the content folders, which names its missions and, for each, the
mission that a victory leads to and the one that a defeat leads to;
without a mission for defeat, the same mission is played again, and
without one for victory the campaign ends. The loader refuses a campaign
whose start or links name none of its missions. The player's progress,
the next mission and the missions won, lies in `campaign-<name>.lua` in
the player's folder and is written after every mission that ended. The
file format of decision 14 named a `.phc` package; a campaign is now a
plain data file that a game or a mod brings, since packages of their own
are what mods already are.

### A3. The reference of the interfaces

The reference is generated from the code, so it cannot drift from it
(tooling, `tools/docs/makeReference.py`). `docs/reference/c.md` lists
every declaration of the public headers with the comment above it, and
`docs/reference/lua.md` gathers the listings that the Lua interfaces keep
at the top of their sources: missions, computer opponents, behaviours,
the manifest of mods and campaigns. The test `referenceCheck` fails when
the written reference differs from what the code gives. The Lua
interfaces have a version (`strategy/data/luaInterface.h`), which scripts
read as `mission.interfaceVersion`, `opponent.interfaceVersion` and
`behaviour.interfaceVersion`; a mod states the version it needs with
`interface` in `mod.lua`, and the loader refuses a mod that needs a newer
one. It grows by one whenever a Lua function is added or changes. The C
interface keeps its semantic version (`phantom/version.h`).

### A4. Linux

Linux is a platform of the engine from its second decision, so its
check is tooling, not code (`tools/linux`). `testInDocker.sh` builds a
Debian stable container with Clang, CMake, Ninja and the development
packages that SDL's Linux back ends need (X11 with XTest and XFixes,
Wayland with libdecor, ALSA, PulseAudio, PipeWire, udev, D-Bus, DRM and
GBM, OpenGL, EGL and Vulkan headers), mounts the repository read-only,
keeps the build in a Docker volume and runs CTest. The first runs found
three faults that macOS hid, now fixed:

- A test initialised a static array with a `const` object, which C17
  does not count as a constant; Apple's Clang accepts it, Clang 14 does
  not. The object is a macro now.
- The CMake scripts that tests run with `-P` set no policies, so an
  older CMake read `IN_LIST` the old way. Every script now states
  `cmake_minimum_required(VERSION 3.25)`, as the project does.
- Without a display, SDL fails before the GPU device is asked for, so
  the drawing runs failed instead of reporting themselves skipped. Their
  skip pattern now covers both messages.

All 104 tests pass in the container, twelve that draw are skipped, and
the headless runs end with the same state hashes as on the Mac, which
confirms that the simulation is the same on both. Running the GPU tests
on Linux needs a machine with a graphics card and stays open. (The tenth
milestone runs them in the container on Mesa's lavapipe, a Vulkan driver
on the processor; see `tenthMilestoneLinuxGpu.md`.)


## B. The simulation of the toolkit

Every item of this group works on the toolkit's systems, movement,
combat, harvesting and projectiles, and names things of the genre, so all
of it lives in `src/strategy/simulation` and is written in the
definitions in Lua. Each addition hashes only when a game uses it, so the
definitions of games that do not keep their hashes and their replays.

### B1. Flying units

Flying is a property of a movement class, as `routeFinding.md` foresaw:

    movementClasses = {
        { name = "foot", costs = { ground = 1, rock = 2 } },
        { name = "air", flying = true, altitude = 3 },
    }

A flying class has no costs and an altitude in cells. Its units never
search a route: a move order gives them a route of one waypoint, the goal,
and they fly straight to it over every terrain and every building, at
their altitude above the ground under them (`gridMoveCost` costs them one
everywhere on the map, while route finding keeps reading `gridCost`, which
closes every cell to them, so the cluster map does no work for them).
They join no flow field. They keep apart only from other flying units, a
cell is free for a new unit when no unit of its own layer stands there,
and they never keep a building from being placed under them. Their eye
stands at their altitude, so they see over hills.

A weapon says what it reaches with `targets = { "ground", "air" }`; a
weapon without the list reaches the ground alone, which buildings count
as. A weapon that does not reach a target's layer never picks it, an
attack order on it is ignored by that unit, and a splash spares the layer
its weapon does not reach. The renderer draws flying units after
everything on the ground, at their height.

### B2. Attack moves and formations

Both are flags of the move command, which the command format reserved for
them: `COMMAND_FLAG_ATTACK_MOVE` and `COMMAND_FLAG_FORMATION`; any other
command with a flag is ignored. A move gives every unit a standing order
(`UnitOrder` in `world.h`), which the saved game writes from the sixth
version of the simulation section and older saves read as none.

On an attack move an armed unit searches for enemies while it drives, as
a standing unit does, stops to fight the first within its weapon's range,
and once none is left heads on to its goal; the order ends within two
cells of the goal. A unit without a weapon simply moves.

In formation every member goes to the target plus its offset from the
group's middle, instead of the square rings around the target, and no
member steps further per tick than the slowest member's speed, so the
group arrives in its shape. The limit ends when the unit arrives.

The player arms an attack move with A and gives it with the next left
click on the map or the minimap; Alt held with any move order moves in
formation. Computer opponents give attack moves with
`world.attackMove(units, x, y)` in Lua and `phantomOpponentAttackMove` in
C, which raised the Lua interface to version 2. Key bindings come in C2.

### B3. Harvesters spread, and fields regrow

A harvester that looks for a field takes the nearest cell of its resource
that no other harvester heads for or gathers from, and shares a cell only
when every cell is taken, so a group of harvesters spreads over a field
instead of queueing on one cell. The claims follow from the harvesters'
own states, so nothing new is saved.

A resource regrows when its definition gives a rate in units per second:

    resources = {
        { name = "ore", label = "Ore", startingStock = 1000, regrowth = 0.5 },
    }

Every field of it, emptied ones too, grows back toward the amount that the
map gave it. The units of a tick follow from the tick's number (the units
grown by its end less those grown by its start), so the fields grow by
exactly the rate without a fraction to keep, and a saved game needs only
the amounts it already holds; the capacities come from the map.

### B4. Cliffs and buildings stop straight projectiles

A straight projectile checks its way every half cell. Ground that rises
above its line of flight stops it, a cliff or a ridge between a unit and
its target, and so does a building that is neither its own side's nor its
target. It lands where it was stopped: a building that stopped it takes
the hit, and a projectile with a splash bursts there. A ballistic arc
still flies over everything, which is what makes artillery artillery, and
weapons that hit at once are not checked, as decision 47 left them. The
check uses the grid's buildings and heights alone, so nothing new is
saved.

### B5. Slopes slow climbing units

A ground class may give a climb, which slows its units uphill:

    movementClasses = {
        { name = "wheeled", costs = { ground = 1 }, climb = 2 },
    }

A step that rises takes `1 + climb * grade` times as long, where the grade
is the height gained per world unit of the way, so a wheeled unit with a
climb of two crawls up a grade of a quarter at two thirds of its speed.
Downhill and flat ground do not slow it, and a class without climb, as
every class was before, ignores slopes. Flying classes take no climb.
Route finding still weighs terrain costs alone; a climbing unit takes the
same way and only drives it more slowly, which keeps the routes and their
cache as they are.

## C. The interface

### C1. Scrolling lists and tooltips

Both serve any game and name nothing of the genre, so they are core
(`src/engine/ui`). A list whose rows do not fit draws a scroll bar down
its right side: the wheel scrolls it as before, the thumb can be dragged,
and a click beside the thumb turns a page. A click on a row gives the
list the keys, the arrows, Page Up, Page Down, Home and End, and the
selection is kept in view, until a click elsewhere takes them back.

Tooltips live in `engine/ui/tooltip.h`, apart from the widgets, so that
anything with a box under the mouse can have one: the program marks what
it hovers by a key, and the tooltip shows once the mouse has rested on the
same key for half a second, beside the mouse and within the screen, and
goes as soon as it leaves. Widgets take one with `widgetTooltip`. To time
them, `widgetsBegin` now takes the frame's length and the screen's size in
a `WidgetFrame`.

### C2. Key bindings

The machinery is core and the actions are the toolkit's. The platform
names every key (`platformKeyName`, `platformKeyNamed`: "A", "F10",
"Page Up"); the player's settings keep bindings by the names of the
action and the key, in a list under `keys`, and know no actions;
`engine/ui/keyBindings.h` resolves a game's actions against them, the
settings' key where it is a key that may be bound and the default
otherwise, and assigns a new key by swapping it with the action that had
it. Escape always cancels and binds to nothing. The settings screen has a
Keys page whenever the game gives bindings: every action with its key, a
click waits for the next key, and Defaults restores them.

The toolkit's actions are in `strategy/interface/interfaceKeys.h`: the
four scroll directions, adding to the selection, the attack move, the
formation, quick save and load, the game menu and skipping a cut-scene.
The interface reads every key through them, from the bindings that the
application resolves when a match or the front end starts.

### C3. The sidebar scrolls, takes keys and explains itself

All of it is the toolkit's sidebar (`strategy/interface`). When the
buttons of a tab need more rows than the room between the tabs and the
actions, the area scrolls by rows: the wheel over the buttons moves it, a
thin bar along the sidebar's edge shows where it stands, and opening a
tab starts from its first row. Tab, a bindable action, opens the other
tab. An entity type may name a `hotkey` in its definition, which clicks
its button wherever the button is, unless one of the interface's actions
has that key; the loader refuses a name that is no key. Every button has a
tooltip, with its label and hotkey, its cost and time, the buildings it
still needs and the type's `description`, and so do the tabs and the
actions. The interface times the tooltip with the engine's `Tooltip` and
draws it last over the panel.

### C4. Buildings rise and sink

A picture alone, so it lives in the toolkit's renderer and changes nothing
in the simulation, its hashes or its saves. The renderer reads each
snapshot's events once: a building placed rises from the ground over 0.8
seconds of play, and a building sold sinks where it stood over the same
time after the snapshots no longer hold it. A sprite is drawn from its
bottom up to the share that has risen, and a placeholder block grows from
its middle. The time is counted in ticks and the blend between them, so
the animation follows the game's speed and stops with a paused game, and
loading a game, whose snapshots go back in time, forgets what was under
way.

### C5. The minimap signals attacks

The toolkit's interface watches the snapshots: when one of the local
player's entities has less health than on the tick before, it raises a
signal where the entity stands, plays the game's `underAttack` sound (a
new optional sound of `audio.lua`'s game sounds), and shows "Under
attack". A signal keeps further attacks within twelve cells quiet for ten
seconds, so a battle gives one alarm and not one per shot. The renderer
draws each signal as a red ring on the minimap that widens and fades over
three seconds. It reads only what the snapshot shows the player, so it is
the same in multiplayer and changes nothing in the simulation.

### C6. Panels of the game's own through the public interface

A game in C may hand `phantomRun` panels of its own (`phantom/panel.h`),
up to eight. Every frame that a match is drawn, the window calls each
panel's `onDescribe` with a `PhantomPanel`, through which it adds boxes,
lines of text in the game's fonts, buttons and tooltips over the map
area, and reads what the local player may know: the tick, the player's
stocks and the count of its own entities of a type. Panels are drawn with
the menus' widgets, under the menus, and each has its own band of widget
numbers; a click that a panel's button takes goes no further, to the map
or the sidebar. Panels give no orders and read only the snapshot, so they
stand outside the simulation: they may keep state of their own and use
floating point, and the players of one game may see different panels.
The public functions are in `src/api/panel.c`, the frame's panel in
`strategy/application/gamePanels.h`, and the test game shows the player's
ore with a button for the counts of its units.

## D. Drawing

### D1. Sprites lit with their normal and glow layers

The art tool has packed normal and emissive layers since the third
milestone; now the engine draws with them (core: `engine/render`,
`engine/platform`, `shaders/sprite.hlsl`). A sprite sheet loads both when
they were packed, and a run of the sprite batch carries four layers and
whether it is lit; missing layers stand in as a surface facing the viewer
and no glow. A frame's `GraphicsLighting` holds an ambient light and up
to eight point lights in window units. On a lit run the shader takes the
glow out of the colour, multiplies the rest by the ambient light and by
every point light that the surface's normal faces, fading with distance,
and adds the glow back, so glowing parts shine in the dark; an ambient of
one without lights gives the colour unchanged, so games look as before.
The math works on the stored sRGB values, which is close enough for
flashes and dusk and keeps the shader simple. The ambient light also
multiplies the terrain; the point lights fall on sprites alone.

The toolkit's renderer lights the world, from decals to projectiles, and
leaves the fog, the marks and the panels unlit. A game sets the ambient
in its view, `view = { ..., ambient = { red = 0.6, green = 0.65, blue =
0.9 } }`, kept in whole percent so the definitions hold no floating
point. Every shot and every landing flashes a warm light for a quarter of
a second, the newest eight that the player sees.

### D2. Hills cast shadows on the terrain

Core (`engine/terrain/terrainShadows.c`, `engine/render`, the terrain
shader). The sun stands where the terrain shader's slope shading already
had it, high in the north-west. Every corner of the cells looks toward it
along the ground in steps of half a cell, and where higher ground rises
above the line toward the sun the corner lies in shadow, softly across
the last half unit of height; all in fixed point. The light of the
corners goes to the graphics card as a texture of one texel per corner,
which the terrain shader samples between the corners and multiplies with
the slope shading and the ambient light. A flat map is lit everywhere, so
it looks as before. When the editor changes heights, only the corners
that the change can shade are lit again: those of the change and those
east and south of it as far as a shadow reaches.

### D3. The terrain is drawn in culled chunks

Core (`engine/platform/graphics.c`, `engine/render/groundRenderer.c`).
The terrain's index buffer lays the cells out chunk by chunk, squares of
32 cells, so every chunk, and every run of neighbouring chunks in a row,
is one range of indices. Each frame names the cells that the view may
show, `GraphicsFrame.terrainView`, which `groundRendererVisibleCells`
finds by picking the view's corners on the ground, its bottom edge moved
down by as much as the highest ground rises on the screen, with a cell of
margin; only the rows of chunks that meet it are drawn, one draw per row.
A region of zero width still draws the whole terrain. This closes the
leftover "drawing only the visible pieces of the terrain mesh on large
maps" of the third milestone.

### D4. BC7 compressed atlases

The pages of sprite sheets can be BC7 blocks, which graphics cards sample
at one byte per pixel instead of four. Encoding is a release step, not a
part of the game: `phantomPack sprites` (core packing,
`engine/pack/texturePacking.c`) encodes every page of `sprites/<view>`
with bc7enc, a single C file under MIT licence vendored in
`vendor/bc7enc` (its C++ successor bc7enc_rdo was passed over to keep the
build in one language), and writes a `.bc7z` file beside it: a small
header and the blocks compressed with deflate, about half the size of the
PNG page (`engine/render/blockTexture.h`). Encoding the test game's
twenty-four pages takes five seconds.

At load, a sprite sheet takes a page's `.bc7z` file when the graphics
card samples BC7, as `SDL_GPUTextureSupportsFormat` tells, and the size
fits its index, and its PNG page otherwise, so a release keeps both. The
lighting layers and the colour layers alike can be compressed. A test
copies the test game, compresses it, removes the colour and mask PNG
pages, draws the crossing from the BC7 pages alone and compares the
picture with the one drawn from PNG pages.

## E. Multiplayer

### E3. The input delay follows the connection

The network's part (`src/network`). Commands of one turn used to take
effect a fixed two turns later. Now the relay pings every player once a
second, at the level of messages, so it measures what the players' turns
really wait for, and keeps a smoothed round trip per slot. A player's
delay is the round trip with twenty milliseconds of margin in whole
turns, plus one, from one to eight turns: it rises at once when the
connection needs more and falls only after five checks in a row agree
(`NET_INPUT_DELAY_SET`). The relay measures against the game's turn
length, which the host and the dedicated server tell it.

The lockstep sends every turn exactly once whatever the delay does. Each
turn it aims at the turn the delay ahead: when the delay has grown, the
turns in between go out empty first; when it has shrunk, the target lies
among turns already sent, so the outbox waits until the target passes
them. Delays may differ between players, and since only the relay's whole
turns reach the simulation, the game stays deterministic. The protocol is
at version 6.

### E2. Chat

The network carries it (`NET_CHAT`): a player sends a line, and the relay
hands it to every player with the writer's slot, so nobody can speak for
another; a client keeps the last sixteen lines. The toolkit shows them
(`strategy/interface/chatPanel.c`): the last six lines at the bottom
left of the map, each after its writer's name from the lobby, fading after
twelve seconds, and all of them while the line to type into is open. The
chat key, Enter by default and bindable as `chat`, opens the line from the
next frame, so the key that opens it does not also end it; Enter sends,
Escape gives up, and while the line is open the interface hears no keys.
The lobby shows the same panel. The engine's widgets gained
`widgetFocus`, which gives a text field the keyboard without a click.

### E1. Games on the local network

The network's part (`network/netDiscovery.c`), with the toolkit's front
end listing what it finds. A host whose game waits in its lobby, in a
window or as a dedicated server, broadcasts a small UDP beacon once a
second to port 47321: the game's name, the engine's version, the
protocol, the relay's port, the map and the free slots. The Multiplayer
screen listens on that port while it shows, lists the games it heard in
the last four seconds, only those of the same protocol, and fills in the
address of the one chosen. Beacons use ENet's plain sockets apart from
the game's connections and are not trusted: joining still goes through
the relay, which checks the engine, the definitions and the map. When
another program holds the port, the list simply stays empty.

### E4. A dump of the last turns when machines disagree

The network keeps what it needs (`netClientRecordTurn`): the last 64
whole turns that the machine ran, each encoded as the relay's message in a
buffer reused from turn to turn, and the state hash the machine reported
after each. When the relay finds the machines disagreeing, every machine
saves its state as before and now also writes a text dump beside it
(`multiplayerWriteDesyncDump`, the toolkit's, which decodes the
commands): the engine's build, the player, the turn of the disagreement,
then every remembered turn with its ticks, its hash and each command's
player, sequence, kind, flags, parameter, target and entities. Laid side
by side, the machines' dumps show the first turn whose hashes differ and
what was ordered in it. A headless run prints where its dump went.

### E5. The viewpoint of a replay

The toolkit's application. A replay starts by showing everything; the
digit keys choose whose eyes the picture shows from then on: 0 everything
again, and a player's number that player's view under the fog of war,
with their sidebar, their economy and their minimap, and a notice says
whom the picture follows. A digit bound to an action of the interface
keeps its action. The fog's view is prepared for replays too, so the
switch costs nothing, and it changes only what is drawn and heard, so the
replay still checks every stored hash.

The chat panel of E2 is this group's other part in the toolkit; with E5
the group is complete.

## F. Saving, sound and text

### F1. Compressed saved games and thumbnails

The format is core (`engine/save/saveFile.c`, its second version): every
section carries its size and its stored size, and its bytes are deflated
with miniz unless that would not make them smaller; the checksum covers
the bytes before compression, so a damaged file is still refused, and the
first version reads as before, as a committed fixture checks. Saved games
of the test game shrink from about 78 to 16 kilobytes.

The thumbnail, which the format held room for since the start, is now
drawn (`rendererThumbnail`, the toolkit's renderer): the minimap's picture
of the whole map as the local player sees it, with a dot in its owner's
colour for every entity in sight, at most 192 pixels along its longer
edge. Every game saved from the window carries one. The engine's panels
gained an image item (`PANEL_IMAGE`), and the Load screen shows the chosen
game's thumbnail beside the list.

### F2. Replays of loaded games

The toolkit's replays (`strategy/replay`, `strategy/match`). The sixth
version of the replay format may carry the saved game it starts from, the
whole `.phs` file, after the map's name. Recording a loaded game writes the
loaded file's bytes there, so the replay needs nothing else; playing such a
replay reads the saved game from memory (`saveFileReadBytes`, core),
restores the world, the mission and the behaviours from it, leaves the
opponents out, since the replay holds their commands, and goes on with the
recorded commands, checking every stored hash. A replay and a saved game
both bring a start, so loading one into the other is refused. Replays of
the earlier versions play as before.

### F3. Music crossfades

Core (`engine/sound/mixer.c`). `mixerFadeToMusic` keeps the piece that
plays as the fading one and lets the new piece in over the given frames,
the new along a sine and the old along a cosine of the same quarter turn,
so their powers add to one and the loudness holds through the change; the
old stream closes when the crossfade ends, and a second change during a
crossfade ends the first at once. Without music playing the new piece
starts at once, and `mixerSetMusic` still changes at once. The toolkit's
game audio crossfades over two seconds whenever the music changes, as a
mission's `playMusic` asks.

### F4. Text beyond Latin letters and from right to left

Core (`engine/render/fonts.c`), since every game with an interface writes
text and none of this names the genre. Shaping is a solved problem with a
few established libraries, so the engine takes one instead of writing its
own: kb_text_shape, a single C header under the zlib licence that
segments text (direction, script, line, word and grapheme breaks) and
applies the OpenType rules of every shaper, Arabic and the Indic scripts
included. HarfBuzz, the reference shaper, is C++ and would bring a second
language and a far larger build; SheenBidi and FriBidi only cover the
bidirectional part. The library and its pinned commit are listed in
`vendor/README.md`.

| Part | Layer | Where |
|---|---|---|
| Fallback fonts per role (`fallbacks` in `game.lua`, at most four) | Engine | `engine/data/fontDefinition.h`, read by `strategy/data/definitionsLoader.c` |
| Shaping, run order and the cache of shaped glyphs | Engine | `engine/render/fonts.c` |
| Requesting the glyphs of the texts of a frame | Engine | `engine/render/panelRenderer.c` (`fontsRequestText`) |
| Arabic and Hebrew fallbacks of the test game | Test game | `tests/game/data/assets/fonts` |

Two paths draw text. A text whose every character the role's own font has
in the atlas of Latin characters is drawn as before, glyph by glyph, so
the look and the cost of Latin text do not change. Any other text is
shaped: the shaper takes each character from the first of the role's
fonts that has it, its own font first, then the fallbacks in their order;
it joins Arabic letters and places marks by the fonts' rules; and it
returns runs of one direction, script and font, whose glyphs are named by
glyph number. A character that no font has is drawn as a question mark,
as before.

The runs come in the order of the text, and the engine puts them into the
order of the eye by rule L2 of the Unicode bidirectional algorithm
(UAX #9): from the highest embedding level down to level 1, every stretch
of runs at that level or above is reversed. The shaper gives each run its
direction but no level, so the level follows from rules W1 to I2 for text
without explicit embeddings: right-to-left runs take level 1, left-to-right
runs level 0, or 2 in a right-to-left paragraph, and a run of digits that
the shaper places in a right-to-left script (it gives digits the script of
the letters before them) takes level 2, so that "x سلام 12 عالم" reads
with the Arabic words around the number and the first Arabic word
rightmost. The paragraph's direction is that of its first letter. Each
line of a wrapped text is shaped on its own, after wrapping, as UAX #9
reorders per line. Two simplifications are known and accepted for an
interface's short texts: a line takes its direction from its own first
letter rather than its paragraph's, and punctuation that trails a
left-to-right number at the end of a right-to-left line stays with the
number.

Shaped glyphs share the atlas with the Latin faces. The atlas is packed by
stb_rect_pack, now compiled with stb_truetype, so the same pack places
both the faces and rectangles for glyphs named by number, which
stb_truetype rasterises one by one. Which glyphs a frame needs is only
known once its texts are shaped, so the panel renderer hands every text
to `fontsRequestText` before the frame is drawn; the glyphs enter a cache
keyed by font file, glyph and size (an open-addressing table of 4096
slots, filled to three quarters), and the atlas is baked again only when
the cache gained a glyph, a size is new or the density changed. Until
then a glyph that is not baked is left out of the layout, for one frame.

The font files are read once even when both roles name them, parsed once
for the shaper (`kbts_FontFromMemory`), and pushed onto one shaper per
role. Measuring a shaped text shapes it, so the fonts are not used from
several threads, which the interface never does. The shaper documents
that it gives no security guarantee for untrusted fonts; Phantom only
reads the fonts that a game folder ships, as for stb_truetype.

The text test checks, with Noto Sans Arabic and Noto Sans Hebrew as the
test game's fallbacks: that Arabic letters join (a word is narrower than
its letters apart), that a Hebrew word's first letter lies rightmost, that
a number after a Hebrew word stands left of it in a Hebrew paragraph, that
a Hebrew word sits between Latin words in a Latin paragraph, and that an
Arabic sentence with a number reads in the right order inside a Latin
paragraph. Removing either the reordering or the level of numbers makes
the test fail.

### F5. Leftover lists brought up to date

Documentation only. The lists of postponed parts in the notes of earlier
milestones and in `docs/roadmap.md` still named items that later work had
done, such as flying units, formations, BC7, the radar building or the
end screen of a mission. Each item was checked against the code, and
every finished one now carries a note of where it was done, in the style
the lists already used ("Done in the sixth milestone."); the notes
themselves keep what was decided at their time. Items that the code
shows still open say so, among them units that move along the coarse
route while they wait, damaged power plants, missions that create
buildings, the limit of 16384 cells of resources, turrets about their
own pivot, picking by pixels, matchmaking and ways through routers. The
roadmap gained a section for this milestone.
