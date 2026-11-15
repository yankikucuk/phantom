# The strategy toolkit: everything that real-time strategy games share,
# from the simulation of their entities to their interface, kept free of
# any one game's content, which lives in games/<name>.

# The simulation must stay free of floating point; the floatCheck test in
# tests/CMakeLists.txt enforces this for every file in strategy/simulation.
add_library(phantomSimulation STATIC
    simulation/buildCommands.c
    simulation/clusterMap.c
    simulation/clusterSearch.c
    simulation/combatSystem.c
    simulation/commandSystem.c
    simulation/commands.c
    simulation/craterLog.c
    simulation/factorySystem.c
    simulation/flowField.c
    simulation/gameComponents.c
    simulation/gameSystems.c
    simulation/grid.c
    simulation/harvestSystem.c
    simulation/movementSystem.c
    simulation/routeFinding.c
    simulation/routeHeap.c
    simulation/routePlanner.c
    simulation/routeSystem.c
    simulation/projectileSystem.c
    simulation/searchMarks.c
    simulation/sightSystem.c
    simulation/world.c
    simulation/worldQueries.c
    simulation/worldState.c)
target_link_libraries(phantomSimulation PUBLIC phantomCore phantomTerrain PRIVATE phantomWarnings)

# The mission runtime runs a mission's Lua script inside the simulation and
# gives it the mission interface.
add_library(phantomMission STATIC
    mission/mission.c
    mission/missionActions.c
    mission/missionApi.c
    mission/missionState.c)
target_link_libraries(phantomMission PUBLIC phantomScript phantomSimulation
    PRIVATE lua phantomWarnings)

# The opponent runtime runs a computer opponent's Lua script inside the
# simulation. It only reads the world and turns its decisions into commands.
add_library(phantomOpponent STATIC
    opponent/opponent.c
    opponent/opponentActions.c
    opponent/opponentApi.c)
target_link_libraries(phantomOpponent PUBLIC phantomScript phantomSimulation
    PRIVATE lua phantomWarnings)

# The definitions of a game and its maps, loaded through the script host
# and converted into the C structures of the simulation, and the .phx
# packages of maps.
add_library(phantomData STATIC
    data/audioDefinitions.c
    data/campaign.c
    data/definitionsLoader.c
    data/economyDefinitions.c
    data/mapList.c
    data/mapLoader.c
    data/mapPackage.c
    data/mods.c)
target_link_libraries(phantomData PUBLIC phantomEngineData phantomTerrain phantomSimulation
    PRIVATE miniz phantomKeyNames phantomWarnings)
# The battle music turns its half-life into a share per tick with powf.
if(UNIX AND NOT APPLE)
    target_link_libraries(phantomData PUBLIC m)
endif()

# Replay files, which record the start of a game and its commands.
add_library(phantomReplay STATIC
    replay/replay.c)
target_link_libraries(phantomReplay PUBLIC phantomSimulation PRIVATE phantomWarnings)

# The Lua behaviours of mods: components and systems that mods write in
# Lua, which run in the match's worlds beside the game's own in C.
add_library(phantomBehaviour STATIC
    behaviour/behaviours.c)
target_link_libraries(phantomBehaviour PUBLIC phantomScript phantomData phantomSimulation
    PRIVATE lua phantomWarnings)

# A match ties the definitions, the map, the world, the mission and the
# replays together.
add_library(phantomMatch STATIC
    match/gameCode.c
    match/match.c)
target_link_libraries(phantomMatch PUBLIC phantomData phantomReplay phantomMission phantomOpponent
    phantomBehaviour phantomSave
    PRIVATE phantomWarnings)

# Multiplayer games: a match run in lockstep through the network's client.
add_library(phantomMultiplayer STATIC
    multiplayer/multiplayerGame.c
    multiplayer/multiplayerSession.c)
target_link_libraries(phantomMultiplayer PUBLIC phantomNet phantomMatch PRIVATE phantomPlatform
    phantomWarnings)

# The audio of a game's events, played through the platform's output.
add_library(phantomAudio STATIC
    audio/battleMusic.c
    audio/gameAudio.c)
target_link_libraries(phantomAudio PUBLIC phantomSound phantomData phantomPlatform
    PRIVATE phantomWarnings)

# The scene of a strategy game: the terrain, the entities, the fog of war,
# the marks and the panel, drawn on the graphics card through the camera.
add_library(phantomScene STATIC
    render/renderer.c)
target_link_libraries(phantomScene PUBLIC phantomRender phantomData PRIVATE phantomWarnings)

# The local player's interface: the selection, orders, the sidebar, placing
# buildings, and the panels of missions and the lobby.
add_library(phantomInterface STATIC
    interface/chatPanel.c
    interface/interface.c
    interface/interfaceKeys.c
    interface/interfaceState.c
    interface/lobbyPanel.c
    interface/missionPanel.c
    interface/placement.c
    interface/sidebar.c)
target_link_libraries(phantomInterface PUBLIC phantomScene phantomUi phantomNet phantomVideo
    PRIVATE phantomWarnings)

# The map editor's library: brushes, placing and the history of a map open
# in the editor, without windows or drawing, so the tests drive it directly.
add_library(phantomEditor STATIC
    editor/editorBrush.c
    editor/editorDocument.c
    editor/editorHeights.c
    editor/editorHistory.c
    editor/editorLooks.c)
target_link_libraries(phantomEditor PUBLIC phantomData PRIVATE phantomWarnings)
if(UNIX AND NOT APPLE)
    target_link_libraries(phantomEditor PUBLIC m)
endif()

# The art pipeline turns the models of a game's entity types and props into
# sprites: it reads the render recipes and writes the sprite packages.
add_library(phantomArt STATIC
    art/recipe.c
    art/spritePackage.c)
target_link_libraries(phantomArt PUBLIC phantomArtTools phantomData phantomRender
    PRIVATE phantomWarnings)

# The application of a strategy game: the command line, the window or the
# headless mode, the lobby, matches, saves, replays and multiplayer. The
# public phantomRun runs it for a game's description.
add_library(phantomApplication STATIC
    application/application.c
    application/dedicatedServer.c
    application/frontEnd.c
    application/gameMenu.c
    application/gamePanels.c
    application/headlessMultiplayer.c
    application/lobbyScreen.c)
target_link_libraries(phantomApplication PUBLIC phantomInterface phantomMatch phantomMultiplayer
    phantomAudio phantomVideo PRIVATE phantomWarnings)
