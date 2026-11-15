-- The sand rover is a fast, light vehicle of the mod, drawn from the
-- mod's own sprite.
units[#units + 1] = {
    name = "sandRover",
    base = "vehicle",
    label = "Sand Rover",
    sprite = "sandRover",
    health = { maximum = 120 },
    movement = { speed = 4 },
    build = { cost = { ore = 600 }, time = 8 },
}
