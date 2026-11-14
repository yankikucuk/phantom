-- The definitions of the broken test game. The unit asks for a movement
-- class called hover, but only foot is defined.
terrainClasses = { { name = "ground" } }
movementClasses = { { name = "foot", costs = { ground = 1 } } }
units = {
    {
        name = "drifter",
        radius = 0.5,
        movement = { class = "hover", speed = 2, turnRate = 90 },
    },
}
buildings = {}
