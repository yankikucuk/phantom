# Every test is a small program that returns a non-zero status when one of
# its checks fails. The tests that load data find the test game and the
# fixtures through the two folders defined here.

function(phantomTest name)
    add_executable(${name} ${name}.c)
    target_link_libraries(${name} PRIVATE ${ARGN} phantomWarnings)
    target_compile_definitions(${name} PRIVATE
        PHANTOM_GAME_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/game/data"
        PHANTOM_FIXTURE_FOLDER="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
        PHANTOM_TEST_OUTPUT="${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME ${name} COMMAND ${name})
endfunction()

phantomTest(arenaTest phantomCore)
phantomTest(handleTest phantomCore)
phantomTest(poolTest phantomCore)
phantomTest(fixedPointTest phantomCore)
phantomTest(angleTest phantomCore)
phantomTest(randomTest phantomCore)
phantomTest(stateHashTest phantomCore)
phantomTest(byteStreamTest phantomCore)
phantomTest(determinismTest phantomMatch)
phantomTest(luaDeterministicTest lua)
phantomTest(scriptSandboxTest phantomScript)
phantomTest(missionTest phantomMission)
phantomTest(nativeMissionTest phantomApi phantomMission)
phantomTest(definitionsTest phantomData)
phantomTest(mapTest phantomData)
phantomTest(mapPackageTest phantomData)
phantomTest(editorTest phantomEditor)
phantomTest(widgetTest phantomInterface)
phantomTest(netLockstepTest phantomNet)
phantomTest(netDiscoveryTest phantomNet)
phantomTest(netGameTest phantomMultiplayer)
phantomTest(netJoinTest phantomMultiplayer)
phantomTest(fuzzSmokeTest phantomFuzzTargets)
phantomTest(editorRenderTest phantomEditor phantomScene)
target_sources(editorRenderTest PRIVATE ${PROJECT_SOURCE_DIR}/src/programs/phantomEdit/editorScene.c)
phantomTest(routeFindingTest phantomSimulation)
phantomTest(routePlannerTest phantomSimulation)
phantomTest(groupMoveTest phantomSimulation)
phantomTest(waitingWalkTest phantomSimulation)
phantomTest(terrainHeightTest phantomSimulation)
phantomTest(terrainShadowTest phantomTerrain)
phantomTest(roadCurveTest phantomTerrain)
phantomTest(blockTextureTest phantomPack)
phantomTest(largeMapTest phantomSimulation)
# The largest map is written as a package into a copy of the test game's
# data and played from there, as a game plays its maps.
phantomTest(largestMapTest phantomMatch miniz)
add_test(NAME largestMapCopy
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/game/data"
            "${CMAKE_CURRENT_BINARY_DIR}/largestGame")
set_tests_properties(largestMapCopy PROPERTIES FIXTURES_SETUP largestGame)
set_tests_properties(largestMapTest PROPERTIES FIXTURES_REQUIRED largestGame)
phantomTest(commandsTest phantomSimulation)
phantomTest(combatTest phantomSimulation)
phantomTest(projectileTest phantomSimulation)
phantomTest(flightTest phantomSimulation)
phantomTest(ordersTest phantomSimulation)
phantomTest(craterLogTest phantomSimulation)
phantomTest(sightTest phantomSimulation)
phantomTest(economyTest phantomSimulation)
phantomTest(productionTest phantomSimulation)
phantomTest(replayTest phantomMatch)
phantomTest(worldStateTest phantomMatch)
phantomTest(worldStateLargeTest phantomSimulation)
phantomTest(saveFileTest phantomSave)
phantomTest(savedGameTest phantomMatch)
phantomTest(worldQueriesTest phantomMatch)
phantomTest(opponentTest phantomMatch)
phantomTest(opponentRunTest phantomMatch)
phantomTest(modsTest phantomMatch)
phantomTest(campaignTest phantomData)
phantomTest(frontEndTest phantomApplication)
phantomTest(gameMenuTest phantomApplication)
phantomTest(nativeOpponentTest phantomApi phantomMatch)
phantomTest(gamePanelTest phantomApi phantomApplication)
phantomTest(chatPanelTest phantomInterface)
phantomTest(gameComponentTest phantomApi phantomData)
phantomTest(audioTest phantomSound opusenc)
phantomTest(resamplerTest phantomSound)
phantomTest(gameAudioTest phantomAudio phantomMatch)
phantomTest(battleMusicTest phantomAudio)
phantomTest(soundPackingTest phantomPack phantomAudio)
phantomTest(videoDecoderTest phantomVideo)
phantomTest(videoPlayerTest phantomVideo)
phantomTest(videoRenderTest phantomInterface phantomMatch phantomVideo)
phantomTest(missionRunTest phantomMatch)
phantomTest(crowdTest phantomMatch)
phantomTest(terrainTest phantomData)
phantomTest(cameraTest phantomRender)
phantomTest(textTest phantomRender phantomData)
phantomTest(textDrawTest phantomRender phantomData)
phantomTest(terrainDrawTest phantomRender phantomData)
phantomTest(renderTest phantomScene phantomMatch)
phantomTest(spriteTest phantomScene phantomMatch)
phantomTest(shadowMaskTest phantomRender)
phantomTest(spriteBatchTest phantomRender)
phantomTest(platformLifetimeTest phantomRender)
phantomTest(parallelTest phantomPlatform)
phantomTest(sidebarTest phantomInterface phantomMatch)
phantomTest(interfaceTest phantomInterface)
phantomTest(interfaceStateTest phantomInterface)
phantomTest(spriteIndexTest phantomArt)
phantomTest(packerTest phantomArt)
phantomTest(renderCacheTest phantomArt)

# The public interface is tested as a game uses it: through the shared
# library and the public headers alone.
add_executable(publicInterfaceTest publicInterfaceTest.c)
target_link_libraries(publicInterfaceTest PRIVATE phantomLibrary phantomWarnings)
add_test(NAME publicInterfaceTest COMMAND publicInterfaceTest)

# The shared library exports only the names of the public interface. On
# Windows the export table is checked through the marks of the functions.
if(NOT WIN32)
    find_program(phantomNm NAMES llvm-nm nm REQUIRED)
    add_test(NAME exportCheck
        COMMAND ${CMAKE_COMMAND} -D "library=$<TARGET_FILE:phantomLibrary>" -D "nm=${phantomNm}"
                -P "${PROJECT_SOURCE_DIR}/cmake/exportCheck.cmake")
    # The twin runs the check on a library that leaks a name, and passes
    # only if the check fails.
    add_library(leakingLibrary SHARED fixtures/exports/leakingLibrary.c)
    add_test(NAME exportCheckDetectsLeaks
        COMMAND ${CMAKE_COMMAND} -D "library=$<TARGET_FILE:leakingLibrary>" -D "nm=${phantomNm}"
                -P "${PROJECT_SOURCE_DIR}/cmake/exportCheck.cmake")
    set_tests_properties(exportCheckDetectsLeaks PROPERTIES WILL_FAIL TRUE)
endif()

# The render, sprite and sidebar tests need a graphics card, and they exit with 77
# without one. None of the tests runs Blender: the sprite tests read the
# packed sprites that are committed in tests/game/data/sprites.
set_tests_properties(renderTest editorRenderTest spriteTest shadowMaskTest platformLifetimeTest sidebarTest videoRenderTest frontEndTest
    textDrawTest terrainDrawTest
    PROPERTIES SKIP_RETURN_CODE 77)

# The angle and camera tests compare with the C library's sin() and sqrt().
if(UNIX)
    target_link_libraries(audioTest PRIVATE m)
    target_link_libraries(resamplerTest PRIVATE m)
    target_link_libraries(gameAudioTest PRIVATE m)
    target_link_libraries(battleMusicTest PRIVATE m)
    target_link_libraries(videoRenderTest PRIVATE m)
    target_link_libraries(videoPlayerTest PRIVATE m)
    target_link_libraries(interfaceTest PRIVATE m)
    target_link_libraries(angleTest PRIVATE m)
    target_link_libraries(cameraTest PRIVATE m)
    target_link_libraries(spriteIndexTest PRIVATE m)
endif()

# The simulation must not contain floating point. The second test runs the
# same check on a sample that does, and passes only if the check fails.
add_test(NAME floatCheck
    COMMAND ${CMAKE_COMMAND} -D "folder=${PROJECT_SOURCE_DIR}/src/strategy/simulation"
            -P "${PROJECT_SOURCE_DIR}/cmake/floatCheck.cmake")
add_test(NAME floatCheckDetectsFloats
    COMMAND ${CMAKE_COMMAND} -D "folder=${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
            -P "${PROJECT_SOURCE_DIR}/cmake/floatCheck.cmake")
set_tests_properties(floatCheckDetectsFloats PROPERTIES WILL_FAIL TRUE)
# The third runs it on a sample that computes in floating point through
# math.h alone, without a keyword or a literal of its own.
add_test(NAME floatCheckDetectsMathFunctions
    COMMAND ${CMAKE_COMMAND} -D "folder=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hiddenFloats"
            -P "${PROJECT_SOURCE_DIR}/cmake/floatCheck.cmake")
set_tests_properties(floatCheckDetectsMathFunctions PROPERTIES WILL_FAIL TRUE)

# No source file may include a header of a layer above its own, as
# docs/decisions/engineLayers.md decides. The second test runs the check on
# a fixture whose engine file includes a strategy header, and passes only if
# the check fails.
add_test(NAME layerCheck
    COMMAND ${CMAKE_COMMAND} -D "folder=${PROJECT_SOURCE_DIR}/src"
            -P "${PROJECT_SOURCE_DIR}/cmake/layerCheck.cmake")
add_test(NAME layerCheckDetectsUpwardIncludes
    COMMAND ${CMAKE_COMMAND} -D "folder=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/layers"
            -P "${PROJECT_SOURCE_DIR}/cmake/layerCheck.cmake")
set_tests_properties(layerCheckDetectsUpwardIncludes PROPERTIES WILL_FAIL TRUE)

# The test game includes nothing but the public headers, as an outside game
# would have to. The second test runs the check on a fixture that reaches
# into the engine, and passes only if the check fails.
add_test(NAME publicCheck
    COMMAND ${CMAKE_COMMAND} -D "folder=${CMAKE_CURRENT_SOURCE_DIR}/game"
            -P "${PROJECT_SOURCE_DIR}/cmake/publicCheck.cmake")
add_test(NAME publicCheckDetectsInternalIncludes
    COMMAND ${CMAKE_COMMAND} -D "folder=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/publicOnly"
            -P "${PROJECT_SOURCE_DIR}/cmake/publicCheck.cmake")
set_tests_properties(publicCheckDetectsInternalIncludes PROPERTIES WILL_FAIL TRUE)

# The reference of the C and Lua interfaces in docs/reference is generated
# from the code, and must be generated anew whenever the code changes.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME referenceCheck
        COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/tools/docs/makeReference.py" --check)
endif()

# The committed shader translations must belong to the current sources. The
# second test runs the check on a fixture whose source has changed since its
# manifest was written, and passes only if the check fails.
add_test(NAME shaderCheck
    COMMAND ${CMAKE_COMMAND} -D "folder=${PROJECT_SOURCE_DIR}/shaders"
            -P "${PROJECT_SOURCE_DIR}/cmake/shaderCheck.cmake")
add_test(NAME shaderCheckDetectsChanges
    COMMAND ${CMAKE_COMMAND} -D "folder=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/shaders"
            -P "${PROJECT_SOURCE_DIR}/cmake/shaderCheck.cmake")
set_tests_properties(shaderCheckDetectsChanges PROPERTIES WILL_FAIL TRUE)

# The kit is installed and the project template is built against it, as a
# game outside the repository is built. A cross build cannot run the result.
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME kitCheck
        COMMAND ${CMAKE_COMMAND} -D "build=${PROJECT_BINARY_DIR}"
                -D "output=${CMAKE_CURRENT_BINARY_DIR}/kitCheck"
                -D "template=${PROJECT_SOURCE_DIR}/templates/game"
                -D "generator=${CMAKE_GENERATOR}" -D "compiler=${CMAKE_C_COMPILER}"
                -D "flags=${CMAKE_C_FLAGS}" -D "linkerFlags=${CMAKE_EXE_LINKER_FLAGS}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/kitCheck.cmake")
    set_tests_properties(kitCheck PROPERTIES TIMEOUT 300)
endif()

# The test game is a program of its own, made like any outside game.
add_subdirectory(game)
set(testGameFolder "${CMAKE_CURRENT_SOURCE_DIR}/game")

# The headless mode must run the test game and print the final state hash.
# The program finds its data folder relative to the test game's folder.
add_test(NAME headlessRun COMMAND testGame --headless --ticks 600
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessRun PROPERTIES
    PASS_REGULAR_EXPRESSION "^tick 600 hash 0x[0-9a-f]+")

# A headless run records a replay, and a second run plays it back and must
# report that every stored hash matches.
add_test(NAME headlessRecord
    COMMAND testGame --headless --ticks 300 --record "${CMAKE_CURRENT_BINARY_DIR}/headless.phr"
    WORKING_DIRECTORY "${testGameFolder}")
add_test(NAME headlessReplay
    COMMAND testGame --headless --replay "${CMAKE_CURRENT_BINARY_DIR}/headless.phr"
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessRecord PROPERTIES FIXTURES_SETUP headlessReplayFile)
set_tests_properties(headlessReplay PROPERTIES
    FIXTURES_REQUIRED headlessReplayFile
    PASS_REGULAR_EXPRESSION "replay verified: 300 ticks, 11 hashes match")

# A run that draws reports one of these when the machine has no graphics
# card or no display, as a container has none, and its test is skipped.
set(noGraphics "creating the offscreen GPU device failed|SDL_Init failed: No available video device")

# A headless run draws its last tick into a PNG file in each view, once on
# the crossing and once on the skirmish, where the turrets have turned away
# from their hulls. Without a graphics card the run cannot draw, and the
# tests report themselves skipped.
foreach(viewName IN ITEMS Front Isometric)
    string(TOLOWER "${viewName}" view)
    add_test(NAME headlessDump${viewName}
        COMMAND testGame --headless --ticks 90 --view ${view}
                --dump "${CMAKE_CURRENT_BINARY_DIR}/${view}Frame.png"
        WORKING_DIRECTORY "${testGameFolder}")
    add_test(NAME headlessDumpSkirmish${viewName}
        COMMAND testGame --headless --map skirmish --ticks 45 --view ${view}
                --dump "${CMAKE_CURRENT_BINARY_DIR}/${view}Skirmish.png"
        WORKING_DIRECTORY "${testGameFolder}")
    set_tests_properties(headlessDump${viewName} headlessDumpSkirmish${viewName} PROPERTIES
        PASS_REGULAR_EXPRESSION "frame saved to"
        SKIP_REGULAR_EXPRESSION "${noGraphics}")
endforeach()

# The sprite sheets of a copy of the test game are compressed into BC7, and a
# headless run of the copy draws the crossing from them; the picture must
# match the one drawn from the PNG pages but for the small errors of the
# compression. Without a graphics card that takes BC7 the run draws from the
# PNG pages, and without one at all it is skipped.
set(compressedGame "${CMAKE_CURRENT_BINARY_DIR}/compressedGame")
add_executable(imageCompare imageCompare.c)
target_link_libraries(imageCompare PRIVATE phantomPlatform phantomWarnings)
add_test(NAME compressedSpritesCopy
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${testGameFolder}/data" "${compressedGame}")
add_test(NAME compressedSpritesPack
    COMMAND phantomPackTool sprites --game "${compressedGame}")
set_tests_properties(compressedSpritesCopy PROPERTIES FIXTURES_SETUP compressedCopy)
set_tests_properties(compressedSpritesPack PROPERTIES
    FIXTURES_REQUIRED compressedCopy FIXTURES_SETUP compressedSprites
    PASS_REGULAR_EXPRESSION "sprites: 48 pages compressed")
# The colour and mask pages are then taken out of the copy, so its sprites
# can come only from their BC7 files.
set(pngPages "")
foreach(view IN ITEMS front isometric)
    foreach(layer IN ITEMS color mask)
        foreach(page IN ITEMS 1 2)
            foreach(scale IN ITEMS 1 2 4)
                list(APPEND pngPages
                    "${compressedGame}/sprites/${view}/${layer}Page${page}Scale${scale}.png")
            endforeach()
        endforeach()
    endforeach()
endforeach()
add_test(NAME compressedSpritesOnly COMMAND ${CMAKE_COMMAND} -E rm -f ${pngPages})
set_tests_properties(compressedSpritesOnly PROPERTIES
    FIXTURES_REQUIRED compressedSprites FIXTURES_SETUP compressedOnly)
add_test(NAME headlessDumpCompressed
    COMMAND testGame --headless --game "${compressedGame}" --ticks 90 --view front
            --dump "${CMAKE_CURRENT_BINARY_DIR}/compressedFrame.png"
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessDumpCompressed PROPERTIES
    FIXTURES_REQUIRED "compressedSprites;compressedOnly" FIXTURES_SETUP compressedFrame
    PASS_REGULAR_EXPRESSION "frame saved to"
    FAIL_REGULAR_EXPRESSION "cannot be read"
    SKIP_REGULAR_EXPRESSION "${noGraphics}")
set_tests_properties(headlessDumpFront PROPERTIES FIXTURES_SETUP frontFrame)
add_test(NAME compressedFrameMatches
    COMMAND imageCompare "${CMAKE_CURRENT_BINARY_DIR}/frontFrame.png"
            "${CMAKE_CURRENT_BINARY_DIR}/compressedFrame.png" 3)
set_tests_properties(compressedFrameMatches PROPERTIES
    FIXTURES_REQUIRED "compressedFrame;frontFrame" SKIP_RETURN_CODE 77)

# A headless run plays the test video before the game, decoding every picture.
add_test(NAME headlessVideo
    COMMAND testGame --headless --video data/videos/tourSmall.webm --ticks 30
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessVideo PROPERTIES PASS_REGULAR_EXPRESSION "video: 540 pictures")

# A headless run plays the test mission for ten seconds and reports that its
# outcome is still open.
add_test(NAME headlessMission COMMAND testGame --headless --mission foothold --ticks 300
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessMission PROPERTIES
    PASS_REGULAR_EXPRESSION "tick 300 hash 0x[0-9a-f]+\nmission: undecided")

# Mods given on the command line load in their order: the first changes the
# definitions, and the second brings the map that the run plays as a
# mission. The run reports every mod it loaded.
add_test(NAME headlessMods
    COMMAND testGame --headless --mod "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/mods/heavyTanks"
            --mod "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/mods/siege" --mission siege --ticks 90
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessMods PROPERTIES
    PASS_REGULAR_EXPRESSION "mod heavyTanks 1.0.0.*mod siege 0.2.0.*mission: player 1 won")

# The regeneration mod's riflemen heal themselves in Lua during a headless
# run, without a failing update.
add_test(NAME headlessBehaviours
    COMMAND testGame --headless --mod "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/mods/regeneration"
            --opponent 1=standard --opponent 2=standard --ticks 1800
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessBehaviours PROPERTIES
    PASS_REGULAR_EXPRESSION "mod regeneration 1.0.0.*tick 1800 hash"
    FAIL_REGULAR_EXPRESSION "behaviours: [0-9]+ errors|failed at tick")

# A mod's assets draw the map it brings: its desert terrain set paints the
# ground with its sand and the game's rock, and its sand rover is drawn
# from the mod's own sprites. Without a graphics card the test is skipped.
add_test(NAME headlessModAssets
    COMMAND testGame --headless --mod "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/mods/desertLook"
            --map dunes --ticks 30 --dump "${CMAKE_CURRENT_BINARY_DIR}/dunes.png"
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessModAssets PROPERTIES
    PASS_REGULAR_EXPRESSION "frame saved to"
    FAIL_REGULAR_EXPRESSION "sprite sandRover is missing|could not be created|left out"
    SKIP_REGULAR_EXPRESSION "${noGraphics}")

# A headless run plays the mission that the test game wrote in C, which the
# map outpost names, until the blue player has held out and won.
add_test(NAME headlessNativeMission COMMAND testGame --headless --mission outpost --ticks 700
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessNativeMission PROPERTIES
    PASS_REGULAR_EXPRESSION "mission: player 1 won\n"
    FAIL_REGULAR_EXPRESSION "script errors")

# A headless run of the test mission draws its objectives and its first
# message over the map into a PNG file.
add_test(NAME headlessDumpMission
    COMMAND testGame --headless --mission foothold --ticks 90
            --dump "${CMAKE_CURRENT_BINARY_DIR}/missionFront.png"
    WORKING_DIRECTORY "${testGameFolder}")
set_tests_properties(headlessDumpMission PROPERTIES
    PASS_REGULAR_EXPRESSION "frame saved to"
    SKIP_REGULAR_EXPRESSION "${noGraphics}")

# A headless run saves the game halfway, a second run loads it and plays on,
# and the two halves must end with the same state hash as one whole run,
# once on the crossing and once in the test mission.
add_test(NAME headlessSaveAndLoad
    COMMAND ${CMAKE_COMMAND} -D "phantom=$<TARGET_FILE:testGame>"
            -D "saveFile=${CMAKE_CURRENT_BINARY_DIR}/headless.phs" -D half=300 -D whole=900
            -P "${PROJECT_SOURCE_DIR}/cmake/savedRunCheck.cmake"
    WORKING_DIRECTORY "${testGameFolder}")
add_test(NAME headlessMissionSaveAndLoad
    COMMAND ${CMAKE_COMMAND} -D "phantom=$<TARGET_FILE:testGame>"
            -D "saveFile=${CMAKE_CURRENT_BINARY_DIR}/headlessMission.phs"
            -D "arguments=--mission;foothold" -D half=1500 -D whole=3000
            -P "${PROJECT_SOURCE_DIR}/cmake/savedRunCheck.cmake"
    WORKING_DIRECTORY "${testGameFolder}")

# Two computer opponents play each other headless; a game saved halfway and
# loaded again must end like the game played in one run.
add_test(NAME headlessOpponentsSaveAndLoad
    COMMAND ${CMAKE_COMMAND} -D "phantom=$<TARGET_FILE:testGame>"
            -D "saveFile=${CMAKE_CURRENT_BINARY_DIR}/headlessOpponents.phs"
            -D "arguments=--opponent;1=standard:normal;--opponent;2=standard:hard"
            -D half=3001 -D whole=6000
            -P "${PROJECT_SOURCE_DIR}/cmake/savedRunCheck.cmake"
    WORKING_DIRECTORY "${testGameFolder}")

# The packages of the test maps must match their folders, as the converter
# of phantomEdit writes them.
foreach(map crossing skirmish foothold)
    string(SUBSTRING ${map} 0 1 first)
    string(TOUPPER ${first} first)
    string(SUBSTRING ${map} 1 -1 rest)
    add_test(NAME mapPackageCurrent${first}${rest}
        COMMAND ${CMAKE_COMMAND}
            -DCONVERTER=$<TARGET_FILE:phantomEdit>
            -DGAME_FOLDER=${testGameFolder}/data
            -DMAP=${map}
            -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/converted${first}${rest}.phx
            -P ${CMAKE_CURRENT_SOURCE_DIR}/checkMapPackage.cmake)
endforeach()

# Two processes of the engine play a multiplayer game over the loopback
# address and must end in the same state. The script needs a POSIX shell.
if(UNIX)
    add_test(NAME headlessMultiplayer
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/headlessMultiplayer.sh $<TARGET_FILE:testGame>
            ${testGameFolder}/data ${CMAKE_CURRENT_BINARY_DIR} 44123)
    # Two processes play through a third that runs as the dedicated server.
    add_test(NAME headlessDedicatedServer
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/headlessDedicatedServer.sh $<TARGET_FILE:testGame>
            ${testGameFolder}/data ${CMAKE_CURRENT_BINARY_DIR} 44127)
    set_tests_properties(headlessDedicatedServer PROPERTIES TIMEOUT 180)
    # Separate processes join a running game and resume a saved one; it uses two ports.
    add_test(NAME headlessJoinResume
        COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/headlessJoinResume.sh $<TARGET_FILE:testGame>
            ${testGameFolder}/data ${CMAKE_CURRENT_BINARY_DIR} 44125)
endif()

# Every test keeps the player's files (saved games, autosaves, settings,
# multiplayer starts) in a folder of its own inside the build tree, through
# PHANTOM_USER_FOLDER, so the tests never touch the files of the person
# running them and tests that run at once never share them.
get_property(phantomTests DIRECTORY PROPERTY TESTS)
foreach(phantomTest IN LISTS phantomTests)
    set_property(TEST ${phantomTest} APPEND PROPERTY ENVIRONMENT
        "PHANTOM_USER_FOLDER=${CMAKE_CURRENT_BINARY_DIR}/userFolders/${phantomTest}")
endforeach()
