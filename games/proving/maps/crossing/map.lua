-- The crossing is the test map of the proving ground. A ridge of rock
-- runs from north to south through the middle of the map, and cliffs sit
-- inside it. Infantry can climb over the rock, while vehicles have to use
-- the open pass in the middle, while tanks may crawl over the rock. Each
-- player starts with an outpost, eight riflemen, three scouts and two
-- tanks.
map = {
    title = "The Crossing",
    width = 48,
    height = 32,

    -- The terrain set in the game's terrain folder paints the cells, and
    -- each cell has four by four material weights.
    terrainSet = "highland",
    weightsPerCell = 4,

    -- Players are numbered from 1 in the order of this list. Colours are
    -- given as red, green and blue between 0 and 255.
    players = {
        { name = "Blue", color = { 64, 132, 236 } },
        { name = "Red", color = { 226, 72, 60 } },
    },

    -- The cell layer. Every character of a row is one cell, and the legend
    -- names the terrain class of each character. The first row is the
    -- northern edge of the map, so it holds the cells with the largest y.
    terrain = {
        legend = { ["."] = "ground", ["r"] = "rock", ["#"] = "cliff" },
        rows = {
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
            ".....................r####r.....................",
            "..............##.....r####r........rrrrr........",
            "..............##.....r####r........rrrrr........",
            "..............##.....r####r........rrrrr........",
            ".....................rrrrrr........rrrrr........",
            ".....................rrrrrr.....................",
            ".....##..............rrrrrr.....................",
            ".....##..............rrrrrr.....................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            ".....................rrrrrr..............##.....",
            ".....................rrrrrr..............##.....",
            ".....................rrrrrr.....................",
            "........rrrrr........rrrrrr.....................",
            "........rrrrr........r####r.....##..............",
            "........rrrrr........r####r.....##..............",
            "........rrrrr........r####r.....##..............",
            ".....................r####r.....................",
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
            ".....................rrrrrr.....................",
        },
    },

    -- The units on the map when the game starts. Positions are in cells,
    -- measured from the south-western corner, and the facing is in degrees,
    -- counted from east toward north. A building's position is the centre
    -- of its footprint.
    units = {
        { player = 1, type = "outpost", x = 4, y = 16, facing = 0 },
        { player = 1, type = "rifleman", x = 9.5, y = 14.5, facing = 0 },
        { player = 1, type = "rifleman", x = 10.5, y = 14.5, facing = 0 },
        { player = 1, type = "rifleman", x = 9.5, y = 15.5, facing = 0 },
        { player = 1, type = "rifleman", x = 10.5, y = 15.5, facing = 0 },
        { player = 1, type = "rifleman", x = 9.5, y = 16.5, facing = 0 },
        { player = 1, type = "rifleman", x = 10.5, y = 16.5, facing = 0 },
        { player = 1, type = "rifleman", x = 9.5, y = 17.5, facing = 0 },
        { player = 1, type = "rifleman", x = 10.5, y = 17.5, facing = 0 },
        { player = 1, type = "scout", x = 13, y = 14, facing = 0 },
        { player = 1, type = "scout", x = 13, y = 16, facing = 0 },
        { player = 1, type = "scout", x = 13, y = 18, facing = 0 },
        { player = 1, type = "tank", x = 7, y = 12.5, facing = 0 },
        { player = 1, type = "tank", x = 7, y = 19.5, facing = 0 },
        { player = 2, type = "outpost", x = 44, y = 16, facing = 180 },
        { player = 2, type = "rifleman", x = 38.5, y = 14.5, facing = 180 },
        { player = 2, type = "rifleman", x = 37.5, y = 14.5, facing = 180 },
        { player = 2, type = "rifleman", x = 38.5, y = 15.5, facing = 180 },
        { player = 2, type = "rifleman", x = 37.5, y = 15.5, facing = 180 },
        { player = 2, type = "rifleman", x = 38.5, y = 16.5, facing = 180 },
        { player = 2, type = "rifleman", x = 37.5, y = 16.5, facing = 180 },
        { player = 2, type = "rifleman", x = 38.5, y = 17.5, facing = 180 },
        { player = 2, type = "rifleman", x = 37.5, y = 17.5, facing = 180 },
        { player = 2, type = "scout", x = 35, y = 14, facing = 180 },
        { player = 2, type = "scout", x = 35, y = 16, facing = 180 },
        { player = 2, type = "scout", x = 35, y = 18, facing = 180 },
        { player = 2, type = "tank", x = 41, y = 12.5, facing = 180 },
        { player = 2, type = "tank", x = 41, y = 19.5, facing = 180 },
    },
}
