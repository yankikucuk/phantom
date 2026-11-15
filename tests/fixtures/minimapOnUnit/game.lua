-- A small game whose unit claims to provide the minimap, which only a
-- building may do, so its definitions are refused.
game = {
    title = "Minimap on a unit",
    ticksPerSecond = 30,
    fogOfWar = false,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
