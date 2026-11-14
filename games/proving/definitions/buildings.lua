-- The buildings of the proving ground. A building is an entity with the
-- building component, which makes it occupy a footprint of cells. The
-- outpost also lists a weapon, so it defends itself without any special
-- code in the engine.
buildings = {
    {
        name = "outpost",
        radius = 1,
        sprite = "outpost",
        health = { maximum = 600 },
        building = { width = 2, height = 2 },
        weapon = { range = 5, damage = 12, cooldown = 1.5 },
        sight = { range = 8 },
    },
}
