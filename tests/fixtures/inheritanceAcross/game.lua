-- A game whose unit names a building as its base; the loader must refuse it.
game = {
    title = "inheritanceAcross",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
