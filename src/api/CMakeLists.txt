# The public interface of the engine, as docs/decisions/engineSdk.md
# decides: the one shared library that games link, built from the layers
# below. Its headers lie in include/phantom; only the functions they mark
# with PHANTOM_API are exported, so the engine's internal names never meet
# a game's own names.

set(phantomPublicHeaders "${PROJECT_SOURCE_DIR}/include")
set(phantomGeneratedHeaders "${PROJECT_BINARY_DIR}/include")
configure_file("${phantomPublicHeaders}/phantom/version.h.in"
    "${phantomGeneratedHeaders}/phantom/version.h" @ONLY)

# The public headers alone, for code that may use nothing else, such as
# the layers below when they share a public type.
add_library(phantomPublicHeaders INTERFACE)
target_include_directories(phantomPublicHeaders INTERFACE
    "${phantomPublicHeaders}" "${phantomGeneratedHeaders}")

add_library(phantomLibrary SHARED
    fixed.c
    game.c
    version.c)
set_target_properties(phantomLibrary PROPERTIES
    OUTPUT_NAME phantom
    C_VISIBILITY_PRESET hidden
    VERSION "${PROJECT_VERSION}"
    SOVERSION "${PROJECT_VERSION_MAJOR}")
target_compile_definitions(phantomLibrary PRIVATE PHANTOM_BUILDING)
target_link_libraries(phantomLibrary
    PUBLIC phantomPublicHeaders
    PRIVATE phantomCore phantomApplication phantomWarnings)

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
