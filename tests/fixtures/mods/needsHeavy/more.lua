for _, unit in ipairs(units) do
    if unit.name == "tank" then
        unit.health.maximum = unit.health.maximum + 1
    end
end
