-- The render recipe of the tank. The art tool phantomArt renders the model
-- in tank.py with these settings, and the definitions name it with
-- sprite = "tank".
--
-- A vehicle is rendered in 32 facings. The hull and the turret are parts
-- of their own: the turret is drawn over the hull and turns by the
-- turret's own angle, so the recipe marks it with turns = true. It turns
-- about its pivot, which lies 0.12 cells ahead of the hull's middle, and
-- its shadow turns with it.
recipe = {
    model = "tank.py",
    facings = 32,
    parts = {
        { name = "hull", animations = { { name = "idle", frames = 1 } } },
        {
            name = "turret",
            turns = true,
            pivot = { x = 0.12, y = 0 },
            animations = { { name = "idle", frames = 1 } },
        },
    },
}
