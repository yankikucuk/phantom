# Builds the Lua library from the upstream sources. The stand-alone
# interpreter and compiler are left out because the engine embeds Lua.

file(GLOB luaSources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
list(REMOVE_ITEM luaSources
    "${CMAKE_CURRENT_SOURCE_DIR}/src/lua.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/luac.c")

add_library(lua STATIC ${luaSources})
target_include_directories(lua SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

# POSIX mode gives the standard library safe temporary files and pipes.
# Windows needs no extra definition.
if(UNIX)
    target_compile_definitions(lua PRIVATE LUA_USE_POSIX)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(lua PUBLIC m)
endif()
