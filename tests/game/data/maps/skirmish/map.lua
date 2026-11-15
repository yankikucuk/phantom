-- The skirmish is a small test map on which the two sides start within
-- range of each other. The tanks face north and south, so their turrets
-- have to turn toward the enemy across the map while their hulls keep
-- their course. Each side also has a refinery whose harvester gathers the
-- ore at the edges. The tests save pictures of this map to show the sprites.
map = {
    title = "The Skirmish",
    width = 20,
    height = 12,

    terrainSet = "highland",
    weightsPerCell = 4,

    players = {
        { name = "Blue", color = { 64, 132, 236 } },
        { name = "Red", color = { 226, 72, 60 } },
    },

    -- The first row is the northern edge of the map.
    terrain = {
        legend = { ["."] = "ground", ["r"] = "rock" },
        rows = {
            "....................",
            "....................",
            "....................",
            ".........rr.........",
            "........rrrr........",
            "........rrrr........",
            ".........rr.........",
            "....................",
            "....................",
            "....................",
            "....................",
            "....................",
        },
    },

    -- Two fields of ore lie at the northern and southern edges.
    resources = {
        legend = {
            ["o"] = { type = "ore", amount = 300 },
        },
        rows = {
            "........oooo........",
            "........oooo........",
            "....................",
            "....................",
            "....................",
            "....................",
            "....................",
            "....................",
            "....................",
            "....................",
            "........oooo........",
            "........oooo........",
        },
    },

    -- Positions are in cells from the south-western corner, and facings in
    -- degrees from east toward north.
    units = {
        { player = 1, type = "outpost", x = 3, y = 6, facing = 0 },
        { player = 1, type = "tank", x = 7.5, y = 3.5, facing = 90 },
        { player = 1, type = "tank", x = 7.5, y = 8.5, facing = 90 },
        { player = 1, type = "rifleman", x = 5.5, y = 5.5, facing = 0 },
        { player = 1, type = "rifleman", x = 5.5, y = 6.5, facing = 30 },
        { player = 2, type = "outpost", x = 17, y = 6, facing = 180 },
        { player = 2, type = "tank", x = 12.5, y = 3.5, facing = 270 },
        { player = 2, type = "tank", x = 12.5, y = 8.5, facing = 270 },
        { player = 2, type = "rifleman", x = 14.5, y = 5.5, facing = 180 },
        { player = 2, type = "rifleman", x = 14.5, y = 6.5, facing = 210 },
        { player = 1, type = "refinery", x = 4.5, y = 10, facing = 0 },
        { player = 1, type = "harvester", x = 6.5, y = 10.5, facing = 0 },
        { player = 2, type = "refinery", x = 15.5, y = 2, facing = 180 },
        { player = 2, type = "harvester", x = 13.5, y = 1.5, facing = 180 },
    },
}
