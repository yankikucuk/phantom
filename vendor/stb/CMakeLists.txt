# Builds the font rasteriser stb_truetype from its single upstream header.
# The header holds the whole library, and truetype.c, which belongs to
# Phantom, compiles its implementation once. The library is built without
# Phantom's warning policy, like the other vendored code.

add_library(stbTruetype STATIC truetype.c)
target_include_directories(stbTruetype SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(UNIX AND NOT APPLE)
    target_link_libraries(stbTruetype PUBLIC m)
endif()
