-- The foothold is the test mission of the proving ground. Its folder holds
-- the map and the script mission.lua, which makes it a mission rather than
-- a skirmish map; `testGame --mission foothold` plays it.
--
-- A ridge of rock runs from north to south through the middle of the map,
-- with cliffs inside it and an open pass in the middle. The blue base lies
-- in the south-west, with its construction yard, a power plant, barracks,
-- a refinery with its harvester and a small army. The red outpost guards
-- the north-east, fed by a power plant of its own, so destroying that
-- plant silences the outpost's gun.
map = {
    title = "Foothold",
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
