# Configures the vendored libraries in vendor/. SDL is reduced to a
# static library without its tests, examples or install rules, and the
# others are built by their own small build files: Lua, stb_truetype, the
# Opus libraries (libopus, libogg, opusfile and libopusenc), the FLAC and
# WAV decoders of dr_libs, the AV1 decoder dav1d, the WebM demuxer nestegg,
# the zip library miniz, the network transport ENet, the BC7 encoder
# bc7enc and the text shaper kb_text_shape.

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_UNINSTALL OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(SDL_OPENVR OFF CACHE BOOL "" FORCE)

add_subdirectory(vendor/sdl EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/lua EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/stb EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/opus EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/ogg EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/opusfile EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/opusenc EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/dr EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/dav1d EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/nestegg EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/miniz EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/enet EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/bc7enc EXCLUDE_FROM_ALL SYSTEM)
add_subdirectory(vendor/kb EXCLUDE_FROM_ALL SYSTEM)
