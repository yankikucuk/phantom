-- The render recipe of the tank's shell. The art tool phantomArt renders
-- the model in shell.py with these settings, and the tank's projectile in
-- definitions/units.lua names it with sprite = "shell".
--
-- A shell flies in any direction, so it is rendered in sixteen facings.
recipe = {
    model = "shell.py",
    facings = 16,
    parts = {
        { name = "shell", animations = { { name = "idle", frames = 1 } } },
    },
}
