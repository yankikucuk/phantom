# Each layer of the engine is a static library, so that the tests can
# link exactly the layers they exercise. Headers are included relative to
# this folder, for example "core/arena.h".

add_library(phantomCore STATIC
    core/angle.c
    core/arena.c
    core/fixedPoint.c
    core/handle.c
    core/pool.c
    core/random.c
    core/stateHash.c)
target_include_directories(phantomCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(phantomCore PRIVATE phantomWarnings)
