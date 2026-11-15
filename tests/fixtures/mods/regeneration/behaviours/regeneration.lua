-- A rifleman heals itself by the amount once a second, at most limit
-- times; its state counts the heals, so a saved game remembers them.
behaviour.component("regeneration", {
    slot = "afterCombat",
    interval = 30,
    update = function(entity, parameters, state)
        local heals = state.heals or 0
        if heals >= parameters.limit then
            return
        end
        local unit = world.unit(entity)
        if unit ~= nil and unit.health < unit.maxHealth then
            world.heal(entity, parameters.amount)
            state.heals = heals + 1
        end
    end,
})
