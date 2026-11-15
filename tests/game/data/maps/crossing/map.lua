-- The crossing is the test map of the proving ground. A ridge of rock
-- runs from north to south through the middle of the map, and cliffs sit
-- inside it. Infantry can climb over the rock, while vehicles have to use
-- the open pass in the middle, while tanks may crawl over the rock. Each
-- player starts with an outpost, eight riflemen, three scouts and two
-- tanks, and with a construction yard, a refinery and a harvester in the
-- corner behind its army. Every side has two fields of ore of its own,
-- and a rich field lies in the middle of the pass.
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

    -- The resource layer has the same rows as the cell layer. A dot is a
    -- cell without resources, and the legend tells which resource every
    -- other character holds and how many units of it each such cell holds
    -- at the start. Harvesters can drive over the fields.
    resources = {
        legend = {
            ["o"] = { type = "ore", amount = 300 },
            ["O"] = { type = "ore", amount = 600 },
        },
        rows = {
            "......ooooooo...................................",
            "......ooooooo...................................",
            "......ooooooo.............................ooooo.",
            "..........................................ooooo.",
            "..........................................ooooo.",
            "..........................................ooooo.",
            "..........................................ooooo.",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "......................OOOO......................",
            "......................OOOO......................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            "................................................",
            ".ooooo..........................................",
            ".ooooo..........................................",
            ".ooooo..........................................",
            ".ooooo..........................................",
            ".ooooo.............................ooooooo......",
            "...................................ooooooo......",
            "...................................ooooooo......",
        },
    },

    -- The units on the map when the game starts. Positions are in cells,
    -- measured from the south-western corner, and the facing is in degrees,
    -- counted from east toward north. A building's position is the centre
    -- of its footprint. The buildings of the economy come last, so the
    -- tests can keep counting the other units from the start of the list.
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
        { player = 1, type = "constructionYard", x = 5.5, y = 26.5, facing = 0 },
        { player = 1, type = "refinery", x = 12.5, y = 26, facing = 0 },
        { player = 1, type = "harvester", x = 10.5, y = 23.5, facing = 90 },
        { player = 2, type = "constructionYard", x = 42.5, y = 5.5, facing = 180 },
        { player = 2, type = "refinery", x = 35.5, y = 6, facing = 180 },
        { player = 2, type = "harvester", x = 37.5, y = 8.5, facing = 270 },
    },
}
