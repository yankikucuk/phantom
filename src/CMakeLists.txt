# The sources are split into layers, as docs/decisions/engineLayers.md
# decides: the engine's core services, the network, the strategy toolkit,
# the public interface (docs/decisions/engineSdk.md) and the programs. A
# layer's libraries link only the libraries of the layers before it. Headers are included relative to this folder with their
# layer, for example "engine/core/arena.h".

# The public headers in include/phantom depend on nothing, so every layer
# may include them: the layers below share the public types of the
# handlers that games write, such as the definition of a mission.
set(phantomPublicHeaders "${PROJECT_SOURCE_DIR}/include")
set(phantomGeneratedHeaders "${PROJECT_BINARY_DIR}/include")
configure_file("${phantomPublicHeaders}/phantom/version.h.in"
    "${phantomGeneratedHeaders}/phantom/version.h" @ONLY)
add_library(phantomPublicHeaders INTERFACE)
target_include_directories(phantomPublicHeaders INTERFACE
    "${phantomPublicHeaders}" "${phantomGeneratedHeaders}")

add_subdirectory(engine)
add_subdirectory(network)
add_subdirectory(strategy)
add_subdirectory(api)
add_subdirectory(programs)
