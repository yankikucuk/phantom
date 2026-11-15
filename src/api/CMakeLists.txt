# The public interface of the engine, as docs/decisions/engineSdk.md
# decides: the one shared library that games link, built from the layers
# below. Its headers lie in include/phantom; only the functions they mark
# with PHANTOM_API are exported, so the engine's internal names never meet
# a game's own names.

# The implementation is compiled once, so the internal tests can link the
# same objects as the shared library together with the layers below.
add_library(phantomApi OBJECT
    component.c
    fixed.c
    game.c
    mission.c
    opponent.c
    panel.c
    version.c
    world.c)
set_target_properties(phantomApi PROPERTIES C_VISIBILITY_PRESET hidden)
target_compile_definitions(phantomApi PUBLIC PHANTOM_BUILDING)
target_link_libraries(phantomApi PUBLIC phantomPublicHeaders phantomApplication
    PRIVATE phantomWarnings)

add_library(phantomLibrary SHARED $<TARGET_OBJECTS:phantomApi>)
set_target_properties(phantomLibrary PROPERTIES
    OUTPUT_NAME phantom
    C_VISIBILITY_PRESET hidden
    VERSION "${PROJECT_VERSION}"
    SOVERSION "${PROJECT_VERSION_MAJOR}")
# A game finds the public headers in the source and build trees while the
# engine builds, and in the kit's include folder once it is installed.
target_include_directories(phantomLibrary PUBLIC
    "$<BUILD_INTERFACE:${phantomPublicHeaders};${phantomGeneratedHeaders}>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(phantomLibrary PRIVATE phantomApplication phantomWarnings)

# The static libraries inside were compiled with default visibility, so the
# linker is told to export only the public names as well. On Windows only
# the functions marked for export leave the library anyway.
if(APPLE)
    target_link_options(phantomLibrary PRIVATE
        "LINKER:-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/exported.txt")
elseif(UNIX)
    target_link_options(phantomLibrary PRIVATE
        "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exported.map")
endif()
