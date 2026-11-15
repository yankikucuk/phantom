-- A terrain set whose normal map names a file outside the game folder,
-- which the loader must refuse.
terrainSet = {
    borderNoise = 0.5,
    materials = {
        {
            name = "plain", texture = "plain.png", class = "ground", scale = 1,
            normalMap = "../plain.png",
        },
    },
}
