-- The rules of the economy of the proving ground.
rules = {
    -- A new building must lie within this many cells of a building that
    -- its owner already has, counted between the edges of their footprints.
    placementDistance = 2,

    -- Selling a building returns this share of its cost.
    sellShare = 0.5,

    -- A building under repair regains this share of its maximum health per
    -- second, and a repair from nothing to full health would cost this
    -- share of the building's cost, paid step by step while it heals.
    repair = { speed = 0.05, costShare = 0.25 },

    -- While a player's buildings use more power than they make, every
    -- factory of that player works at this share of its full speed.
    power = { shortageSpeed = 0.5 },
}
