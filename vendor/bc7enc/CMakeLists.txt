# Builds bc7enc, the BC7 encoder that phantomPack compresses the pages of
# sprite sheets with, from its single upstream source file. Only the tools
# link it; the game reads the compressed blocks as they are.

add_library(bc7enc STATIC bc7enc.c)
target_include_directories(bc7enc SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(UNIX)
    target_link_libraries(bc7enc PRIVATE m)
endif()
