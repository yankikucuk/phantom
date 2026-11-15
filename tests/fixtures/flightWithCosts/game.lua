-- A small game whose flying class lists costs, which a class that flies
-- over everything cannot have, so its definitions are refused.
game = {
    title = "Flight with costs",
    ticksPerSecond = 30,
    fogOfWar = false,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
