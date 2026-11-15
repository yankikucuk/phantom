# Builds the font rasteriser stb_truetype and the rectangle packer
# stb_rect_pack from their single upstream headers.
# Each header holds a whole library, and truetype.c, which belongs to
# Phantom, compiles their implementations once. The library is built without
# Phantom's warning policy, like the other vendored code.

add_library(stbTruetype STATIC truetype.c)
target_include_directories(stbTruetype SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(UNIX AND NOT APPLE)
    target_link_libraries(stbTruetype PUBLIC m)
endif()
