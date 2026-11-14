-- The render recipe of the outpost. The art tool phantomArt renders the
-- model in outpost.py with these settings, and the definitions name it
-- with sprite = "outpost".
--
-- A building never turns, so it is rendered in a single facing.
recipe = {
    model = "outpost.py",
    facings = 1,
    parts = {
        { name = "building", animations = { { name = "idle", frames = 1 } } },
    },
}
