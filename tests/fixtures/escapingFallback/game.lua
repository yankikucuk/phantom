-- A game whose text font names a fallback outside its own folder. The
-- definitions test expects the loader to refuse the path, because a game
-- may only bring files from inside its folder, its fallbacks included.
game = {
    title = "Escaping Fallback",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    fonts = {
        text = { file = "assets/text.ttf", size = 14, fallbacks = { "assets/arabic.ttf", "/outside.ttf" } },
    },
    definitions = {},
}
