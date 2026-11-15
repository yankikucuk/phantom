-- The render recipe of the sand rover, which phantomArt renders into the
-- mod's sprites with --mod. A vehicle is rendered in 32 facings.
recipe = {
    model = "sandRover.py",
    facings = 32,
    parts = {
        { name = "body", animations = { { name = "idle", frames = 1 } } },
    },
}
