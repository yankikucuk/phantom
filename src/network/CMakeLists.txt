# The network of multiplayer games: the messages, the client's lockstep,
# the relay that hands out whole turns, and the ENet transport. It stands
# apart from the strategy toolkit, so the same lockstep and relay can serve
# another simulation or a dedicated server.
add_library(phantomNet STATIC
    netClient.c
    netDiscovery.c
    netLockstep.c
    netProtocol.c
    netRelay.c
    netServer.c
    netServerGame.c
    netTransport.c)
target_link_libraries(phantomNet PUBLIC phantomCore PRIVATE enet phantomWarnings)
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
