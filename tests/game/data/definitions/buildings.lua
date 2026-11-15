-- The buildings of the proving ground. A building is an entity with the
-- building component, which makes it occupy a footprint of cells. The
-- outpost also lists a weapon, so it defends itself without any special
-- code in the engine.
--
-- The power of a building is what it adds to its owner's supply, so a
-- building that uses power has a negative value. A building that says
-- needsPower stops operating while its owner's buildings use more power
-- than they make, so the outpost's gun falls silent. A factory works through
-- a queue of orders for the types that name it in their build table, and
-- the construction yard is the factory of buildings. A building with a
-- free unit brings that unit with it once it has been placed. The power
-- plant says powerFollowsHealth, so a damaged plant makes only the share
-- of its power that its health is of its maximum, rounded down.
buildings = {
    {
        name = "outpost",
        label = "Outpost",
        radius = 1,
        sprite = "outpost",
        health = { maximum = 600 },
        building = { width = 2, height = 2, power = -20, needsPower = true },
        weapon = { range = 5, damage = 12, cooldown = 1.5 },
        sight = { range = 8 },
        build = {
            cost = { ore = 600 },
            time = 15,
            producedBy = { "constructionYard" },
            requires = { "barracks" },
        },
    },
    {
        -- Nothing produces the construction yard, but its cost tells what
        -- selling and repairing it are worth.
        name = "constructionYard",
        label = "Yard",
        radius = 1.5,
        health = { maximum = 1500 },
        building = { width = 3, height = 3, power = 50 },
        factory = { queueLength = 5 },
        sight = { range = 6 },
        build = { cost = { ore = 3000 }, time = 30 },
    },
    {
        name = "powerPlant",
        label = "Power",
        -- The key P clicks the plant's button, and its tooltip ends in the description.
        hotkey = "P",
        description = "Powers the base; buildings that need power stop without it.",
        radius = 1,
        health = { maximum = 500 },
        building = { width = 2, height = 2, power = 100, powerFollowsHealth = true },
        sight = { range = 4 },
        build = { cost = { ore = 300 }, time = 10, producedBy = { "constructionYard" } },
    },
    {
        name = "refinery",
        label = "Refinery",
        radius = 1.5,
        health = { maximum = 900 },
        building = { width = 3, height = 2, power = -30, freeUnit = "harvester" },
        refinery = { accepts = { "ore" } },
        sight = { range = 5 },
        build = {
            cost = { ore = 1500 },
            time = 20,
            producedBy = { "constructionYard" },
            requires = { "powerPlant" },
        },
    },
    {
        name = "barracks",
        label = "Barracks",
        radius = 1,
        health = { maximum = 600 },
        building = { width = 2, height = 2, power = -20 },
        factory = { queueLength = 5 },
        sight = { range = 5 },
        build = {
            cost = { ore = 400 },
            time = 12,
            producedBy = { "constructionYard" },
            requires = { "powerPlant" },
        },
    },
    {
        name = "vehicleFactory",
        label = "Factory",
        radius = 1.5,
        health = { maximum = 1200 },
        building = { width = 3, height = 3, power = -40 },
        factory = { queueLength = 5 },
        sight = { range = 5 },
        build = {
            cost = { ore = 1800 },
            time = 25,
            producedBy = { "constructionYard" },
            requires = { "refinery" },
        },
    },
}
