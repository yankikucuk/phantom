# Builds opusfile, which decodes Ogg Opus files on top of libogg and libopus.
# The parts for reading from the network (http.c and wincerts.c) are left
# out, because Phantom only reads files from disk.

add_library(opusfile STATIC src/info.c src/internal.c src/opusfile.c src/stream.c)
target_include_directories(opusfile SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_definitions(opusfile PRIVATE OP_DISABLE_HTTP OP_HAVE_LRINTF)
target_link_libraries(opusfile PUBLIC opus ogg)
