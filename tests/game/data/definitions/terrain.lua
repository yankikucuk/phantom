-- The terrain classes of the proving ground. A class decides how units
-- move over a cell and whether buildings may stand on it, and the
-- materials of a terrain set in the terrain folder decide how its cells
-- look. Only open ground is buildable.
terrainClasses = {
    { name = "ground", buildable = true },
    { name = "rock" },
    { name = "cliff" },
}
