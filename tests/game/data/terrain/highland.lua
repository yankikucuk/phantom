-- The highland terrain set of the proving ground. Each material names its
-- texture inside the game folder, the terrain class it stands for and the
-- number of cells that one repeat of its texture covers. The first
-- material of a class paints the cells of that class. A material may name a
-- normal map of its texture's size, in the OpenGL convention (green toward
-- the top of the image), which shades the bumps of its surface.
--
-- The border noise says how far noise moves the borders between
-- materials, from 0 for smooth blends to 1 for very ragged ones.
--
-- The decals are images with transparency that maps lay on the ground,
-- stretched over the given width and length in cells; the map editor also
-- lays them along smooth curves as roads, the texture repeating along the
-- curve every length. tools/terrain/makeTestDecals.py draws them.
terrainSet = {
    borderNoise = 0.9,
    materials = {
        {
            name = "grass", texture = "textures/grassyGround.png", class = "ground", scale = 10,
            normalMap = "textures/grassyGroundNormal.png",
        },
        {
            name = "stones", texture = "textures/grayStones.png", class = "rock", scale = 3,
            normalMap = "textures/grayStonesNormal.png",
        },
        {
            name = "darkRock", texture = "textures/darkRock.png", class = "cliff", scale = 3,
            normalMap = "textures/darkRockNormal.png",
        },
    },
    decals = {
        { name = "road", texture = "textures/decals/road.png", width = 2, length = 2 },
        { name = "crater", texture = "textures/decals/crater.png", width = 2.5, length = 2.5 },
        { name = "tracks", texture = "textures/decals/tracks.png", width = 1.5, length = 3 },
    },
}
