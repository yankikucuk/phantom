-- A unit whose base does not exist.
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
    { name = "lonely", base = "nobody", radius = 0.3 },
}
