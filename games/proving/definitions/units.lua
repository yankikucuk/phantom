-- The units of the proving ground. Each unit lists its components, and an
-- entity has exactly the abilities of the components it lists.
--
-- The radius and every range are measured in cells, speeds in cells per
-- second, turn rates in degrees per second and cooldowns in seconds. The
-- sprite names a render recipe in the models folder, whose frames the
-- renderer draws. A unit without a sprite is drawn as the simple shape
-- that its placeholder names: "disc" for infantry or "body" for a
-- vehicle, which is also the shape of a unit whose sprite is missing.
units = {
    {
        name = "rifleman",
        radius = 0.3,
        sprite = "rifleman",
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
    {
        -- The tank aims with its turret, so its hull keeps its course.
        name = "tank",
        radius = 0.5,
        sprite = "tank",
        health = { maximum = 300 },
        movement = { class = "tracked", speed = 2, turnRate = 120 },
        turret = { turnRate = 150 },
        weapon = { range = 5, damage = 25, cooldown = 2 },
        sight = { range = 7 },
    },
}
