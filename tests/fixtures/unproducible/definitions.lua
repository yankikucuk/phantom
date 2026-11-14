-- The definitions of the unproducible test game. The worker names the
-- hut as its producer, but the hut has no factory component.
terrainClasses = { { name = "ground", buildable = true } }
movementClasses = { { name = "foot", costs = { ground = 1 } } }
resources = { { name = "stone", startingStock = 100 } }
rules = {
    placementDistance = 2,
    sellShare = 0.5,
    repair = { speed = 0.1, costShare = 0.5 },
    power = { shortageSpeed = 0.5 },
}
units = {
    {
        name = "worker",
        radius = 0.3,
        movement = { class = "foot", speed = 1, turnRate = 360 },
        build = { cost = { stone = 10 }, time = 2, producedBy = { "hut" } },
    },
}
buildings = {
    { name = "hut", radius = 1, building = { width = 2, height = 2 } },
}
