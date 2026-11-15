-- A small game with a flying movement class, a gunship that flies and
-- hits the ground, and a flak gun that hits the air alone.
game = {
    title = "Flight",
    ticksPerSecond = 30,
    fogOfWar = false,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
