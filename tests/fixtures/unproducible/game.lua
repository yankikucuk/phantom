-- A game whose only unit names a producer that is not a factory. The
-- definitions test expects the loader to reject it with a clear message.
game = {
    title = "Unproducible",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
