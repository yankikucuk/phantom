-- A mod that brings assets of its own: a desert terrain set with a sand
-- texture, a map that uses it, and a sand rover with sprites that
-- phantomArt rendered from the mod's model.
mod = {
    name = "desertLook",
    version = "1.0.0",
    definitions = { "rover.lua" },
    maps = { "dunes" },
    assets = { "terrain", "textures", "models", "sprites" },
}
