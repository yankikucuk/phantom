# The sources are split into layers, as docs/decisions/engineLayers.md
# decides: the engine's core services, the network, the strategy toolkit,
# the public interface (docs/decisions/engineSdk.md) and the programs. A
# layer's libraries link only the libraries of the layers before it. Headers are included relative to this folder with their
# layer, for example "engine/core/arena.h".

add_subdirectory(engine)
add_subdirectory(network)
add_subdirectory(strategy)
add_subdirectory(api)
add_subdirectory(programs)
