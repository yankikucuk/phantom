-- The highland terrain set of the proving ground. Each material names its
-- texture inside the game folder, the terrain class it stands for and the
-- number of cells that one repeat of its texture covers. The first
-- material of a class paints the cells of that class.
--
-- The border noise says how far noise moves the borders between
-- materials, from 0 for smooth blends to 1 for very ragged ones.
--
-- The decals are images with transparency that maps lay on the ground,
-- stretched over the given width and length in cells; the map editor lays
-- roads as chains of them. tools/terrain/makeTestDecals.py draws them.
terrainSet = {
    borderNoise = 0.9,
    materials = {
        { name = "grass", texture = "textures/grassyGround.png", class = "ground", scale = 10 },
        { name = "stones", texture = "textures/grayStones.png", class = "rock", scale = 3 },
        { name = "darkRock", texture = "textures/darkRock.png", class = "cliff", scale = 3 },
    },
    decals = {
        { name = "road", texture = "textures/decals/road.png", width = 2, length = 2 },
        { name = "crater", texture = "textures/decals/crater.png", width = 2.5, length = 2.5 },
        { name = "tracks", texture = "textures/decals/tracks.png", width = 1.5, length = 3 },
    },
}
