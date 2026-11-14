-- A game whose only unit names a movement class that does not exist. The
-- definitions test expects the loader to reject it with a clear message.
game = {
    title = "Broken",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
