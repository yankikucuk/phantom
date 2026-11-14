-- The units of the proving ground. Each unit lists its components, and an
-- entity has exactly the abilities of the components it lists.
--
-- The radius and every range are measured in cells, speeds in cells per
-- second, turn rates in degrees per second and cooldowns in seconds. The
-- sprite names a render recipe in the models folder, whose frames the
-- renderer draws. A unit without a sprite is drawn as the simple shape
-- that its placeholder names: "disc" for infantry or "body" for a
-- vehicle, which is also the shape of a unit whose sprite is missing.
--
-- The build table says what a unit costs of each resource, how many
-- seconds it takes to produce at full speed, which buildings produce it
-- and which buildings its owner must have first. The label names the unit
-- on the buttons of the sidebar.
units = {
    {
        name = "rifleman",
        label = "Rifleman",
        radius = 0.3,
        sprite = "rifleman",
        health = { maximum = 60 },
        movement = { class = "foot", speed = 1.5, turnRate = 720 },
        weapon = { range = 3.5, damage = 6, cooldown = 1.2 },
        sight = { range = 6 },
        build = { cost = { ore = 100 }, time = 4, producedBy = { "barracks" } },
    },
    {
        name = "scout",
        label = "Scout",
        radius = 0.45,
        placeholder = "body",
        health = { maximum = 150 },
        movement = { class = "wheeled", speed = 3.5, turnRate = 240 },
        weapon = { range = 4, damage = 10, cooldown = 0.8 },
        sight = { range = 7 },
        build = { cost = { ore = 400 }, time = 8, producedBy = { "vehicleFactory" } },
    },
    {
        -- The tank aims with its turret, so its hull keeps its course.
        name = "tank",
        label = "Tank",
        radius = 0.5,
        sprite = "tank",
        health = { maximum = 300 },
        movement = { class = "tracked", speed = 2, turnRate = 120 },
        turret = { turnRate = 150 },
        weapon = { range = 5, damage = 25, cooldown = 2 },
        sight = { range = 7 },
        build = {
            cost = { ore = 800 },
            time = 12,
            producedBy = { "vehicleFactory" },
            requires = { "barracks" },
        },
    },
    {
        -- The harvester gathers ore from the fields, carries up to its
        -- capacity and unloads at the nearest refinery of its owner. The
        -- rates are units of ore per second.
        name = "harvester",
        label = "Harvester",
        radius = 0.5,
        placeholder = "body",
        health = { maximum = 450 },
        movement = { class = "tracked", speed = 1.6, turnRate = 120 },
        harvester = { resource = "ore", capacity = 500, gatherRate = 50, unloadRate = 250 },
        sight = { range = 5 },
        build = {
            cost = { ore = 1200 },
            time = 15,
            producedBy = { "vehicleFactory" },
            requires = { "refinery" },
        },
    },
}
