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
# compiled in. cmake/buildStamp.cmake writes it into a header on every
# build (the target always runs, the header changes only with the commit).
set(phantomBuildStamp "${CMAKE_CURRENT_BINARY_DIR}/generated/network/buildStamp.h")
add_custom_target(phantomBuildStamp
    COMMAND "${CMAKE_COMMAND}" -D "SOURCE_DIR=${PROJECT_SOURCE_DIR}"
        -D "OUTPUT=${phantomBuildStamp}" -P "${PROJECT_SOURCE_DIR}/cmake/buildStamp.cmake"
    BYPRODUCTS "${phantomBuildStamp}"
    COMMENT "Naming the commit of the build"
    VERBATIM)
add_dependencies(phantomNet phantomBuildStamp)
target_include_directories(phantomNet PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(phantomNet PRIVATE PHANTOM_VERSION="${PROJECT_VERSION}")
