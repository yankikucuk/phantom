-- The settings of the game. Speeds, ranges and durations are written per
-- second and in cells; the engine converts them while it loads.
game = {
    title = "My Game",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    fogOfWar = true,
    -- phantomArt renders sprites from models at this many times the pixels
    -- per cell, packed in this many levels; the template draws placeholders.
    sprites = { scale = 4, levels = 3 },
    definitions = { "definitions.lua" },
}
