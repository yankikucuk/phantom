terrainClasses = {
    { name = "ground", buildable = true },
}

movementClasses = {
    { name = "foot", costs = { ground = 1 } },
}

resources = {
    { name = "ore", label = "Ore", startingStock = 1000, color = { 222, 176, 74 } },
}

rules = {
    placementDistance = 2,
    sellShare = 0.5,
    repair = { speed = 0.05, costShare = 0.25 },
    power = { shortageSpeed = 0.5 },
}

units = {
    {
        name = "rifleman",
        radius = 0.3,
        health = { maximum = 60 },
        movement = { class = "foot", speed = 1.5, turnRate = 720 },
        tally = {},
        minimapProvider = {},
    },
    {
        name = "medic",
        radius = 0.3,
        health = { maximum = 40 },
        movement = { class = "foot", speed = 1.5, turnRate = 720 },
        heal = { amount = 5, radius = 3, every = 1 },
    },
}

buildings = {
    {
        name = "radarDome",
        radius = 1,
        health = { maximum = 200 },
        building = { width = 2, height = 2 },
        minimapProvider = {},
    },
}
