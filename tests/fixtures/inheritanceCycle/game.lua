-- A game whose two units name each other as their base; the loader must refuse it.
game = {
    title = "inheritanceCycle",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
