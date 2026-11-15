# The engine's core services, which serve any real-time strategy game and
# know nothing of units, buildings or economies. Headers are included
# relative to the src folder, for example "engine/core/arena.h".

set(phantomSourceRoot "${PROJECT_SOURCE_DIR}/src")

# Deterministic numbers, memory, handles and the state hash.
add_library(phantomCore STATIC
    core/angle.c
    core/arena.c
    core/byteStream.c
    core/fixedPoint.c
    core/handle.c
    core/pool.c
    core/random.c
    core/stateHash.c)
target_include_directories(phantomCore PUBLIC "${phantomSourceRoot}")
target_link_libraries(phantomCore PUBLIC phantomPublicHeaders PRIVATE phantomWarnings)

# The script host is the only part of the engine that uses the Lua
# interface. Everything else runs scripts and reads their tables through
# engine/script/script.h.
add_library(phantomScript STATIC
    script/script.c
    script/stateValue.c)
target_link_libraries(phantomScript PUBLIC phantomCore PRIVATE lua phantomWarnings)

# Reading Lua tables into C values, the player's settings, and the
# definitions of the view and the fonts that every layer above shares.
add_library(phantomEngineData STATIC
    data/content.c
    data/loader.c
    data/settings.c
    data/view.c)
target_link_libraries(phantomEngineData PUBLIC phantomScript PRIVATE phantomWarnings)

# The ground of a map: its terrain sets, material weights, heights and props.
# The heights are fixed point, because the simulation stands on them.
add_library(phantomTerrain STATIC
    terrain/propSet.c
    terrain/roadCurve.c
    terrain/terrainHeight.c
    terrain/terrainSet.c
    terrain/terrainShadows.c
    terrain/terrainWeights.c)
target_link_libraries(phantomTerrain PUBLIC phantomEngineData PRIVATE phantomWarnings)
if(UNIX AND NOT APPLE)
    target_link_libraries(phantomTerrain PUBLIC m)
endif()

# Saved game files, which store the sections that the other layers write.
add_library(phantomSave STATIC
    save/saveFile.c)
target_link_libraries(phantomSave PUBLIC phantomCore PRIVATE miniz phantomWarnings)
target_compile_definitions(phantomSave PRIVATE PHANTOM_ENGINE_VERSION="${PROJECT_VERSION}")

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

# The names of the platform's keys, apart from SDL, so the data loaders
# can check the keys that definitions and settings name without a window.
add_library(phantomKeyNames STATIC platform/keyNames.c)
target_include_directories(phantomKeyNames PUBLIC "${phantomSourceRoot}")
target_link_libraries(phantomKeyNames PRIVATE phantomWarnings)

# The platform layer is the only part of the engine that sees SDL. It owns
# the window, input and the GPU device, it draws through the shaders, and it
# runs the jobs that loading spreads over the cores.
add_library(phantomPlatform STATIC
    platform/audioOutput.c
    platform/childProcess.c
    platform/graphics.c
    platform/platform.c
    platform/fileDialog.c
    platform/parallel.c
    "${shaderCode}")
target_include_directories(phantomPlatform PUBLIC "${phantomSourceRoot}")
target_link_libraries(phantomPlatform PUBLIC phantomKeyNames PRIVATE SDL3::SDL3-static phantomWarnings)

# The sound library decodes sounds, streams music and mixes them. It stays
# free of SDL, so the packaging tool can use it without a window.
add_library(phantomSound STATIC
    sound/mixer.c
    sound/musicStream.c
    sound/resampler.c
    sound/sound.c)
target_include_directories(phantomSound PUBLIC "${phantomSourceRoot}")
target_link_libraries(phantomSound PUBLIC drAudio opusfile PRIVATE speexResampler phantomWarnings)
if(UNIX AND NOT APPLE)
    target_link_libraries(phantomSound PUBLIC m)
endif()

# The packaging of a released game: sounds, whose FLAC and WAV masters
# become Opus files as audio.md decides, and the pages of sprite sheets,
# which become BC7 blocks as ninthMilestone.md (D4) decides.
add_library(phantomPack STATIC
    pack/soundPacking.c
    pack/texturePacking.c)
target_link_libraries(phantomPack PUBLIC phantomSound phantomCore phantomRender opusenc
    PRIVATE bc7enc phantomWarnings)

# The video layer decodes cinematic videos, WebM files with AV1 pictures and
# Opus sound, through nestegg, dav1d and libopus, reads their subtitles and
# plays them through the graphics card and the mixer.
add_library(phantomVideo STATIC
    video/subtitles.c
    video/videoControls.c
    video/videoDecoder.c
    video/videoPlayer.c)
target_include_directories(phantomVideo PUBLIC "${phantomSourceRoot}")
target_link_libraries(phantomVideo PUBLIC phantomPlatform phantomSound dav1d nestegg opus
    PRIVATE phantomWarnings)

# The drawing primitives: the sprite batch, atlases, sprite sheets and
# their frame index, fonts shaped with kb_text_shape and rasterised with
# stb_truetype, and the camera of the two views. They use
# floating point, because they lie outside the simulation.
add_library(phantomRender STATIC
    render/atlas.c
    render/blockTexture.c
    render/camera.c
    render/fonts.c
    render/groundRenderer.c
    render/panelRenderer.c
    render/spriteBatch.c
    render/spriteIndex.c
    render/spriteSheet.c
    render/utf8.c)
target_link_libraries(phantomRender PUBLIC phantomPlatform phantomEngineData phantomTerrain
    PRIVATE stbTruetype kbTextShape miniz phantomWarnings)
if(UNIX AND NOT APPLE)
    target_link_libraries(phantomRender PUBLIC m)
endif()

# Interface widgets for tool panels, the builder that fits and wraps the
# texts of panels, and the panel of a cinematic video.
add_library(phantomUi STATIC
    ui/menus.c
    ui/keyBindings.c
    ui/panelBuilder.c
    ui/screenRenderer.c
    ui/tooltip.c
    ui/videoPanel.c
    ui/videoScreen.c
    ui/widgets.c)
target_link_libraries(phantomUi PUBLIC phantomRender phantomVideo PRIVATE phantomWarnings)

# The parts of the sprite pipeline that know nothing of a game: the packer
# of atlas pages and the cache of rendered models.
add_library(phantomArtTools STATIC
    art/packer.c
    art/renderCache.c)
target_link_libraries(phantomArtTools PUBLIC phantomCore PRIVATE phantomWarnings)
