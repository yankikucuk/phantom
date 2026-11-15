-- The movement classes of the proving ground. The cost of a terrain class
-- multiplies the time a unit needs to cross one of its cells. A class
-- that does not list a terrain class cannot enter it, so wheels never
-- leave the ground, tracks crawl slowly over the rocks, and nothing
-- crosses the cliffs.
movementClasses = {
    { name = "foot", costs = { ground = 1, rock = 2 } },
    { name = "wheeled", costs = { ground = 1 } },
    { name = "tracked", costs = { ground = 1, rock = 3 } },
}
