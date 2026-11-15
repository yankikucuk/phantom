-- The render recipe of the rifleman. The art tool phantomArt renders the
-- model in rifleman.py with these settings, and the definitions name it
-- with sprite = "rifleman".
--
-- Infantry is rendered in 16 facings. The renderer shows the animation
-- named "move" while the unit moves and "idle" otherwise. The walk cycle
-- has eight frames and plays at twelve frames per second.
recipe = {
    model = "rifleman.py",
    facings = 16,
    parts = {
        {
            name = "body",
            animations = {
                { name = "idle", frames = 1 },
                { name = "move", frames = 8, framesPerSecond = 12 },
            },
        },
    },
}
