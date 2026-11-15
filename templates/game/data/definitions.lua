-- What the game is made of. The engine's toolkit gives the components
-- below; regeneration is the game's own, which main.c gives the engine.

terrainClasses = {
    { name = "ground", buildable = true },
}

movementClasses = {
    { name = "foot", costs = { ground = 1 } },
}

resources = {
    { name = "gold", label = "Gold", startingStock = 1000, color = { 230, 190, 60 } },
}

rules = {
    placementDistance = 2,
    sellShare = 0.5,
    repair = { speed = 0.05, costShare = 0.25 },
    power = { shortageSpeed = 0.5 },
}

units = {
    {
        name = "soldier",
        radius = 0.3,
        placeholder = "disc",
        health = { maximum = 50 },
        movement = { class = "foot", speed = 1.5, turnRate = 720 },
        weapon = { range = 3, damage = 5, cooldown = 1 },
        sight = { range = 6 },
        regeneration = { amount = 1, every = 2 },
    },
}

buildings = {}
