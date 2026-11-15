-- Runs after the game's definition files, in the same state, so it can
-- change the tables they made.
for _, unit in ipairs(units) do
    if unit.name == "tank" then
        unit.health = { maximum = 999 }
    end
end
