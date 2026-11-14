-- A game whose text font lies outside its own folder. The definitions
-- test expects the loader to refuse the path, because a game may only
-- bring files from inside its folder.
game = {
    title = "Escaping Font",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    fonts = { text = { file = "../outside.ttf", size = 14 } },
    definitions = {},
}
