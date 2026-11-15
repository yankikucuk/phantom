# The executables, which tie the layers together.

# The game.
add_executable(phantom
    phantom/main.c
    phantom/headlessMultiplayer.c
    phantom/lobbyScreen.c)
target_link_libraries(phantom PRIVATE phantomInterface phantomMatch phantomMultiplayer phantomAudio
    phantomVideo phantomWarnings)

# The map editor phantomEdit shows the editor's library through the game's
# renderer, with a tool panel of the engine's widgets.
add_executable(phantomEdit
    phantomEdit/editorMain.c
    phantomEdit/editorScene.c
    phantomEdit/editorTools.c)
target_link_libraries(phantomEdit PRIVATE phantomEditor phantomInterface phantomWarnings)

# The program phantomArt drives Blender and the packer; the game itself
# never links the art pipeline.
add_executable(phantomArtTool phantomArt/artTool.c)
set_target_properties(phantomArtTool PROPERTIES OUTPUT_NAME phantomArt)
target_link_libraries(phantomArtTool PRIVATE phantomArt phantomWarnings)

# The packaging tool of a game's sounds.
add_executable(phantomPackTool phantomPack/packTool.c)
set_target_properties(phantomPackTool PROPERTIES OUTPUT_NAME phantomPack)
target_link_libraries(phantomPackTool PRIVATE phantomPack phantomWarnings)
