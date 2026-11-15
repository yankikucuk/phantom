-- A map one cell wider than the largest that the engine supports, which
-- the loader must refuse before it reads any row.
map = {
    title = "Too Large",
    width = 513,
    height = 8,
    terrainSet = "highland",
    weightsPerCell = 2,
    players = { { name = "One" } },
    terrain = { legend = { ["."] = "ground" }, rows = {} },
}
