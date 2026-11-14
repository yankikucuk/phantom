-- The definitions of the inheritance test game. The soldier is a template;
-- the archer changes its weapon's damage and keeps the rest of the weapon,
-- and the scout archer changes the archer's range and replaces its list
-- of producers, while its cost table is merged.
terrainClasses = { { name = "ground", buildable = true } }
movementClasses = { { name = "foot", costs = { ground = 1 } } }
resources = { { name = "stone", startingStock = 100 }, { name = "wood", startingStock = 50 } }
rules = {
    placementDistance = 2,
    sellShare = 0.5,
    repair = { speed = 0.1, costShare = 0.5 },
    power = { shortageSpeed = 0.5 },
}
buildings = {
    { name = "hut", radius = 1, building = { width = 2, height = 2 }, factory = { queueLength = 3 } },
    { name = "camp", radius = 1, building = { width = 2, height = 2 }, factory = { queueLength = 3 } },
}
units = {
    {
        name = "soldier",
        abstract = true,
        radius = 0.3,
        health = { maximum = 50 },
        movement = { class = "foot", speed = 1, turnRate = 360 },
        weapon = { range = 2, damage = 5, cooldown = 1 },
        build = { cost = { stone = 10 }, time = 2, producedBy = { "hut" } },
    },
    { name = "archer", base = "soldier", weapon = { damage = 7 } },
    {
        name = "scoutArcher",
        base = "archer",
        weapon = { range = 4 },
        build = { cost = { wood = 5 }, producedBy = { "camp" } },
    },
}
