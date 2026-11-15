-- The render recipe of the rock formation. The art tool phantomArt renders
-- the model in rock.py with these settings, and props.lua names it with
-- sprite = "rock".
--
-- A prop is placed with a facing, so it is rendered in eight facings, which
-- lets maps turn the same rocks to look different.
recipe = {
    model = "rock.py",
    facings = 8,
    parts = {
        { name = "rock", animations = { { name = "idle", frames = 1 } } },
    },
}
