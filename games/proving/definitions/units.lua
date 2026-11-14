-- The units of the proving ground. Each unit lists its components, and an
-- entity has exactly the abilities of the components it lists.
--
-- The radius and every range are measured in cells, speeds in cells per
-- second, turn rates in degrees per second and cooldowns in seconds. The
-- placeholder names the simple shape that the renderer draws until real
-- sprites exist: "disc" for infantry or "body" for a vehicle.
units = {
    {
        name = "rifleman",
        radius = 0.3,
        placeholder = "disc",
        health = { maximum = 60 },
        movement = { class = "foot", speed = 1.5, turnRate = 720 },
        weapon = { range = 3.5, damage = 6, cooldown = 1.2 },
        sight = { range = 6 },
    },
    {
        name = "scout",
        radius = 0.45,
        placeholder = "body",
        health = { maximum = 150 },
        movement = { class = "wheeled", speed = 3.5, turnRate = 240 },
        weapon = { range = 4, damage = 10, cooldown = 0.8 },
        sight = { range = 7 },
    },
}
