-- The outpost is the foothold's map with a mission written in C: the
-- test game's program gives the mission "outpost", which map.lua names
-- below, instead of a script beside the map. `testGame --mission outpost`
-- plays it.
map = {
    title = "Outpost",
    mission = "outpost",
    width = 40,
    height = 24,

    terrainSet = "highland",
    weightsPerCell = 4,

    players = {
        { name = "Blue", color = { 64, 132, 236 } },
        { name = "Red", color = { 226, 72, 60 } },
    },

    -- The first row is the northern edge of the map.
    terrain = {
        legend = { ["."] = "ground", ["r"] = "rock", ["#"] = "cliff" },
        rows = {
            "..................rrrr..................",
            "..................rrrr..................",
            "..................rrrr..................",
            "..................rrrr..................",
            "..................r##r..................",
            "..................r##r..................",
            "..................r##r..................",
            "..................r##r..................",
            "..................rrrr..................",
            "..................rrrr..................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "..................rrrr..................",
            "..................rrrr..................",
            "..................rrrr.....rr...........",
            "..................r##r.....rr...........",
            "..................r##r.....rr...........",
            "..................r##r..................",
            "..................r##r..................",
            "..................rrrr..................",
            "..................rrrr..................",
            "..................rrrr..................",
        },
    },

    -- A field of ore lies north of the blue base.
    resources = {
        legend = { ["o"] = { type = "ore", amount = 300 } },
        rows = {
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            ".oooo...................................",
            ".oooo...................................",
            ".oooo...................................",
            ".oooo...................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
            "........................................",
        },
    },

    -- Positions are in cells from the south-western corner, and a
    -- building's position is the centre of its footprint.
    -- The named areas that the mission finds by name: the pass is the open
    -- gap in the middle of the ridge.
    areas = {
        { name = "pass", x = 18, y = 10, width = 4, height = 4 },
    },

    units = {
        { player = 1, type = "constructionYard", x = 4.5, y = 4.5, facing = 0 },
        { player = 1, type = "powerPlant", x = 9, y = 4, facing = 0 },
        { player = 1, type = "barracks", x = 9, y = 8, facing = 0 },
        { player = 1, type = "refinery", x = 4.5, y = 9, facing = 0 },
        { player = 1, type = "harvester", x = 7.5, y = 11.5, facing = 90 },
        { player = 1, type = "rifleman", x = 13.5, y = 6.5, facing = 0 },
        { player = 1, type = "rifleman", x = 14.5, y = 6.5, facing = 0 },
        { player = 1, type = "rifleman", x = 13.5, y = 7.5, facing = 0 },
        { player = 1, type = "rifleman", x = 14.5, y = 7.5, facing = 0 },
        { player = 1, type = "tank", x = 12.5, y = 4.5, facing = 0 },
        { player = 1, type = "tank", x = 12.5, y = 9.5, facing = 0 },
        { player = 2, type = "outpost", x = 32, y = 17, facing = 180 },
        { player = 2, type = "powerPlant", x = 36, y = 20, facing = 180 },
        { player = 2, type = "rifleman", x = 30.5, y = 14.5, facing = 180 },
        { player = 2, type = "rifleman", x = 33.5, y = 14.5, facing = 180 },
    },
}
