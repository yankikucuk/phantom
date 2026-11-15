-- Gives every rifleman the behaviour's component, with its parameters.
for _, unit in ipairs(units) do
    if unit.name == "rifleman" then
        unit.regeneration = { amount = 5, limit = 2 }
    end
end
