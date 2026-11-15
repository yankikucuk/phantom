# Each layer of the engine is a static library, so that the tests can
# link exactly the layers they exercise. Headers are included relative to
# this folder, for example "core/arena.h".

add_library(phantomCore STATIC
    core/angle.c
    core/arena.c
    core/byteStream.c
    core/fixedPoint.c
    core/handle.c
    core/pool.c
    core/random.c
    core/stateHash.c)
target_include_directories(phantomCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(phantomCore PRIVATE phantomWarnings)

# The simulation must stay free of floating point; the floatCheck test in
# tests/CMakeLists.txt enforces this for every file in src/simulation.
add_library(phantomSimulation STATIC
    simulation/buildCommands.c
    simulation/clusterMap.c
    simulation/clusterSearch.c
    simulation/combatSystem.c
    simulation/commandSystem.c
    simulation/commands.c
    simulation/factorySystem.c
    simulation/flowField.c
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
    simulation/terrainHeight.c
    simulation/world.c
    simulation/worldQueries.c
    simulation/worldState.c)
target_link_libraries(phantomSimulation PUBLIC phantomCore PRIVATE phantomWarnings)

# The script host is the only part of the engine that uses the Lua
# interface. Everything else runs scripts and reads their tables through
# script/script.h.
add_library(phantomScript STATIC
    script/script.c
    script/stateValue.c)
target_link_libraries(phantomScript PUBLIC phantomCore PRIVATE lua phantomWarnings)

# The mission runtime runs a mission's Lua script inside the simulation and
# gives it the mission interface. It belongs to the script layer, because it
# uses the Lua interface, and it reaches into the world it runs in.
add_library(phantomMission STATIC
    script/mission.c
    script/missionApi.c
    script/missionState.c)
target_link_libraries(phantomMission PUBLIC phantomScript phantomSimulation
    PRIVATE lua phantomWarnings)

# The opponent runtime runs a computer opponent's Lua script inside the
# simulation. It only reads the world and turns its decisions into commands.
add_library(phantomOpponent STATIC
    script/opponent.c
    script/opponentApi.c)
target_link_libraries(phantomOpponent PUBLIC phantomScript phantomSimulation
    PRIVATE lua phantomWarnings)

# The data layer loads game definitions and maps through the script host
# and converts them into the C structures of the simulation.
add_library(phantomData STATIC
    data/audioDefinitions.c
    data/definitionsLoader.c
    data/economyDefinitions.c
    data/loader.c
    data/mapLoader.c
    data/mapPackage.c
    data/settings.c
    data/spriteIndex.c
    data/propSet.c
    data/terrainSet.c
    data/terrainWeights.c)
target_link_libraries(phantomData PUBLIC phantomScript phantomSimulation PRIVATE miniz phantomWarnings)

# Replay files, which record the start of a game and its commands.
add_library(phantomReplay STATIC
    replay/replay.c)
target_link_libraries(phantomReplay PUBLIC phantomSimulation PRIVATE phantomWarnings)

# Saved game files, which store the sections that the other layers write.
add_library(phantomSave STATIC
    save/saveFile.c)
target_link_libraries(phantomSave PUBLIC phantomCore PRIVATE phantomWarnings)
target_compile_definitions(phantomSave PRIVATE PHANTOM_ENGINE_VERSION="${PROJECT_VERSION}")

# A match ties the definitions, the map, the world, the mission and the
# replays together.
add_library(phantomMatch STATIC
    match/match.c)
target_link_libraries(phantomMatch PUBLIC phantomData phantomReplay phantomMission phantomOpponent
    phantomSave
    PRIVATE phantomWarnings)

# The translated shaders in shaders/compiled are embedded into a generated
# C file, so the executable carries them. The file is generated again
# whenever a translation changes; tools/compileShaders.sh makes them.
set(compiledShaders "${PROJECT_SOURCE_DIR}/shaders/compiled")
file(GLOB shaderTranslations CONFIGURE_DEPENDS
    "${compiledShaders}/*.spv" "${compiledShaders}/*.msl" "${compiledShaders}/*.dxil")
set(shaderCode "${CMAKE_CURRENT_BINARY_DIR}/generated/shaderCode.c")
add_custom_command(OUTPUT "${shaderCode}"
    COMMAND ${CMAKE_COMMAND} -D "folder=${compiledShaders}" -D "output=${shaderCode}"
            -P "${PROJECT_SOURCE_DIR}/cmake/embedShaders.cmake"
    DEPENDS ${shaderTranslations} "${PROJECT_SOURCE_DIR}/cmake/embedShaders.cmake"
    COMMENT "Embedding the translated shaders")

# The platform layer is the only part of the engine that sees SDL. It owns
# the window, input and the GPU device, and it draws through the shaders.
add_library(phantomPlatform STATIC
    platform/audioOutput.c
    platform/graphics.c
    platform/platform.c
    platform/fileDialog.c
    "${shaderCode}")
target_include_directories(phantomPlatform PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(phantomPlatform PRIVATE SDL3::SDL3-static phantomWarnings)

# The sound library decodes sounds, streams music and mixes them, and the
# audio layer plays the sounds of a game's events through the platform's
# audio output. The packaging tool needs only the first, so it stays free of
# SDL. Both use floating point freely, because they lie outside the
# simulation.
add_library(phantomSound STATIC
    audio/mixer.c
    audio/musicStream.c
    audio/sound.c)
target_include_directories(phantomSound PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(phantomSound PUBLIC drAudio opusfile PRIVATE phantomWarnings)
if(UNIX AND NOT APPLE)
    target_link_libraries(phantomSound PUBLIC m)
endif()

add_library(phantomAudio STATIC
    audio/gameAudio.c)
target_link_libraries(phantomAudio PUBLIC phantomSound phantomData phantomPlatform
    PRIVATE phantomWarnings)

# The packaging tool turns a game's FLAC and WAV masters into the Opus files
# of a released game, as audio.md decides.
add_library(phantomPack STATIC
    pack/soundPacking.c)
target_link_libraries(phantomPack PUBLIC phantomSound phantomCore opusenc PRIVATE phantomWarnings)
add_executable(phantomPackTool pack/packTool.c)
set_target_properties(phantomPackTool PROPERTIES OUTPUT_NAME phantomPack)
target_link_libraries(phantomPackTool PRIVATE phantomPack phantomWarnings)

# The video layer decodes cinematic videos, WebM files with AV1 pictures and
# Opus sound, through nestegg, dav1d and libopus, reads their subtitles and
# plays them through the graphics card and the mixer.
add_library(phantomVideo STATIC
    video/subtitles.c
    video/videoDecoder.c
    video/videoPlayer.c)
target_include_directories(phantomVideo PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(phantomVideo PUBLIC phantomPlatform phantomSound dav1d nestegg opus
    PRIVATE phantomWarnings)

# The renderer draws the snapshots on the graphics card through the camera,
# and the interface layer turns the local player's input into commands.
# Both use floating point, which is why they stay outside the simulation.
# The renderer's fonts rasterise their glyphs with stb_truetype.
add_library(phantomRender STATIC
    render/atlas.c
    render/camera.c
    render/fonts.c
    render/renderer.c
    render/spriteBatch.c
    render/spriteSheet.c
    render/utf8.c)
target_link_libraries(phantomRender PUBLIC phantomPlatform phantomData
    PRIVATE stbTruetype phantomWarnings)

add_library(phantomInterface STATIC
    interface/interface.c
    interface/interfaceState.c
    interface/lobbyPanel.c
    interface/missionPanel.c
    interface/panelBuilder.c
    interface/placement.c
    interface/sidebar.c
    interface/videoPanel.c
    interface/widgets.c)
target_link_libraries(phantomInterface PUBLIC phantomRender PRIVATE phantomWarnings)

if(UNIX AND NOT APPLE)
    target_link_libraries(phantomRender PUBLIC m)
endif()

add_executable(phantom main.c headlessMultiplayer.c lobbyScreen.c)
target_link_libraries(phantom PRIVATE phantomInterface phantomMatch phantomMultiplayer phantomAudio
    phantomVideo phantomWarnings)

# The network of multiplayer games: the messages, the client's lockstep,
# the relay that hands out whole turns, and the ENet transport.
add_library(phantomNet STATIC
    net/netClient.c
    net/netLockstep.c
    net/netProtocol.c
    net/netRelay.c
    net/netServer.c
    net/netServerGame.c
    net/netTransport.c)
target_link_libraries(phantomNet PUBLIC phantomSimulation PRIVATE enet phantomWarnings)
# The relay refuses players of another build, so the build's commit is
# compiled in; it is read when CMake configures the build.
execute_process(COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    OUTPUT_VARIABLE phantomBuild OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
    RESULT_VARIABLE phantomBuildResult)
if(NOT phantomBuildResult EQUAL 0 OR phantomBuild STREQUAL "")
    set(phantomBuild "unknown")
endif()
target_compile_definitions(phantomNet PRIVATE
    PHANTOM_VERSION="${PROJECT_VERSION}" PHANTOM_BUILD="${phantomBuild}")

# Multiplayer games: a match run in lockstep through the network's client.
add_library(phantomMultiplayer STATIC
    multiplayer/multiplayerGame.c
    multiplayer/multiplayerSession.c)
target_link_libraries(phantomMultiplayer PUBLIC phantomNet phantomMatch PRIVATE phantomPlatform
    phantomWarnings)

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

# The map editor phantomEdit shows the editor's library through the game's
# renderer, with a tool panel of the interface's widgets.
add_executable(phantomEdit
    editorProgram/editorMain.c
    editorProgram/editorScene.c
    editorProgram/editorTools.c)
target_link_libraries(phantomEdit PRIVATE phantomEditor phantomInterface phantomWarnings)

# The art pipeline turns the models of a game into sprites: it reads the
# render recipes, keeps the render cache, packs atlases and writes the
# frame index. The program phantomArt drives Blender and the packer; the
# engine itself never links this library.
add_library(phantomArt STATIC
    art/packer.c
    art/recipe.c
    art/renderCache.c
    art/spritePackage.c)
target_link_libraries(phantomArt PUBLIC phantomData phantomPlatform PRIVATE phantomWarnings)

add_executable(phantomArtTool art/artTool.c)
set_target_properties(phantomArtTool PROPERTIES OUTPUT_NAME phantomArt)
target_link_libraries(phantomArtTool PRIVATE phantomArt phantomWarnings)
