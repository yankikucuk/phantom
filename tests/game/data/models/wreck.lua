-- The render recipe of the wreck. The art tool phantomArt renders the
-- model in wreck.py with these settings, and props.lua names it with
-- sprite = "wreck".
--
-- It is rendered in sixteen facings, so wrecks can lie at many angles.
recipe = {
    model = "wreck.py",
    facings = 16,
    parts = {
        { name = "wreck", animations = { { name = "idle", frames = 1 } } },
    },
}
