-- The resources of the proving ground. Fields of a resource lie in the
-- cells of a map, harvesters gather them and refineries turn them into
-- the stock of their owner, which pays for everything that is built.
-- Every player starts with the given stock. The label names the resource
-- on the sidebar, and the colour only tells the renderer how the fields
-- look.
resources = {
    { name = "ore", label = "Ore", startingStock = 5000, color = { 222, 176, 74 } },
}
