-- A game whose unit names a base that does not exist; the loader must refuse it.
game = {
    title = "inheritanceMissing",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
