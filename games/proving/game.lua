-- The proving ground is the test game of the engine. It is small on
-- purpose: a few units and buildings are enough to exercise movement,
-- route finding, combat, the economy and production.
--
-- Speeds, ranges and durations are written per second and in cells, and
-- the engine converts them to ticks and to fixed point while it loads.
game = {
    title = "Proving Ground",
    ticksPerSecond = 30,

    -- The front view looks north and down at the given angle, so the grid
    -- appears as squares on the screen. The projection "isometric" turns
    -- the camera by 45 degrees instead, so the grid appears as diamonds;
    -- the option --view chooses either one for a single run.
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },

    -- The sprites are rendered from the models at four times the pixels
    -- per cell and packed in three levels, at the scales four, two and one.
    -- Only the art tool phantomArt reads this table.
    sprites = { scale = 4, levels = 3 },

    -- The definition files are run in this order, in one sandboxed state.
    definitions = {
        "definitions/terrain.lua",
        "definitions/movement.lua",
        "definitions/resources.lua",
        "definitions/rules.lua",
        "definitions/units.lua",
        "definitions/buildings.lua",
    },
}
