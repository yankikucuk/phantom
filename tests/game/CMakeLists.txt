# The test game's program, built the way an outside game is built: it
# links only the shared library and includes only the public headers,
# which the publicCheck test enforces for this folder. It runs from this
# folder, where its data lies in data.
add_executable(testGame main.c)
target_link_libraries(testGame PRIVATE phantomLibrary phantomWarnings)

# On Windows a program finds its libraries beside it, so the engine's
# library is copied next to the test game.
if(WIN32)
    add_custom_command(TARGET testGame POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:testGame>
                $<TARGET_FILE_DIR:testGame>
        COMMAND_EXPAND_LISTS)
endif()
