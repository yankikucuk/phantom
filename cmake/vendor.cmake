# Configures the vendored libraries in vendor/. SDL is reduced to a
# static library without its tests, examples or install rules, and Lua and
# stb_truetype are built by their own small build files.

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
