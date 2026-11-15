-- The first map of the game: open ground with a few soldiers on each side.
-- Positions are in cells from the south-western corner, and the facing is
-- in degrees, counted from east toward north.
map = {
    title = "First Steps",
    width = 24,
    height = 16,
    terrainSet = "plain",
    weightsPerCell = 2,

    players = {
        { name = "Blue", color = { 64, 132, 236 } },
        { name = "Red", color = { 226, 72, 60 } },
    },

    terrain = {
        legend = { ["."] = "ground" },
        rows = {
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
            "........................",
        },
    },

    units = {
        { player = 1, type = "soldier", x = 3.5, y = 7.5, facing = 0 },
        { player = 1, type = "soldier", x = 3.5, y = 8.5, facing = 0 },
        { player = 2, type = "soldier", x = 20.5, y = 7.5, facing = 180 },
        { player = 2, type = "soldier", x = 20.5, y = 8.5, facing = 180 },
    },
}
