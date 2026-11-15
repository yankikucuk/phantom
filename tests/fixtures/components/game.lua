-- A small game whose definitions use components that the test's code
-- defines in C: a medic heals the wounded around it, and every rifleman
-- carries a counter of its own.
game = {
    title = "Components",
    ticksPerSecond = 30,
    fogOfWar = false,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
