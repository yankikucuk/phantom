-- A game whose units inherit from a template and from each other; the definitions test checks the merged values.
game = {
    title = "inherited",
    ticksPerSecond = 30,
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },
    definitions = { "definitions.lua" },
}
