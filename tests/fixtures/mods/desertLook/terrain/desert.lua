-- The desert paints the ground with the mod's sand and the rock and cliff
-- with the game's own textures, which the content folders find in the
-- game's folder.
terrainSet = {
    borderNoise = 0.8,
    materials = {
        { name = "sand", texture = "textures/sand.png", class = "ground", scale = 8 },
        { name = "stones", texture = "textures/grayStones.png", class = "rock", scale = 3 },
        { name = "darkRock", texture = "textures/darkRock.png", class = "cliff", scale = 3 },
    },
    decals = {
        { name = "crater", texture = "textures/decals/crater.png", width = 2.5, length = 2.5 },
    },
}
