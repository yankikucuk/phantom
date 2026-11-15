-- The test game's campaign: the foothold, written in Lua as a mod would,
-- leads on to the outpost, whose mission the test game wrote in C. Losing
-- the outpost falls back to the foothold.
campaign = {
    title = "The Ridge",
    start = "foothold",
    missions = {
        { map = "foothold", won = "outpost" },
        { map = "outpost", lost = "foothold" },
    },
}
