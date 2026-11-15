terrainClasses = {
    { name = "ground", buildable = true },
    { name = "cliff" },
}

-- The air class has no costs: its units fly over every cell at an
-- altitude of three cells. Feet climb slowly: uphill on a grade of one
-- takes them twice as long.
movementClasses = {
    { name = "foot", costs = { ground = 1 }, climb = 1 },
    { name = "air", flying = true, altitude = 3 },
}

-- The ore grows back half a unit a second in every field; the game's
-- other definitions keep to flight.
resources = {
    { name = "ore", label = "Ore", startingStock = 1000, color = { 222, 176, 74 }, regrowth = 0.5 },
}

rules = {
    placementDistance = 2,
    sellShare = 0.5,
    repair = { speed = 0.05, costShare = 0.25 },
    power = { shortageSpeed = 0.5 },
}

units = {
    {
        name = "gunship",
        radius = 0.5,
        health = { maximum = 120 },
        movement = { class = "air", speed = 4, turnRate = 180 },
        weapon = { range = 4, damage = 8, cooldown = 1 },
    },
    {
        name = "flak",
        radius = 0.4,
        health = { maximum = 80 },
        movement = { class = "foot", speed = 1, turnRate = 360 },
        weapon = { range = 6, damage = 10, cooldown = 1, targets = { "air" } },
    },
    {
        name = "rifleman",
        radius = 0.3,
        health = { maximum = 60 },
        movement = { class = "foot", speed = 1.5, turnRate = 720 },
        weapon = { range = 3, damage = 5, cooldown = 1, targets = { "ground", "air" } },
    },
}

buildings = {
    {
        name = "outpost",
        radius = 1,
        health = { maximum = 200 },
        building = { width = 2, height = 2 },
    },
}
