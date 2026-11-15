-- A computer opponent that sends every unit it has at the middle of the map.
function opponent.onStart()
    opponent.state.orders = 0
end

function opponent.onThink()
    local ids = {}
    for _, unit in ipairs(world.myUnits()) do
        if not unit.building then
            ids[#ids + 1] = unit.id
        end
    end
    local width, height = world.mapSize()
    world.move(ids, width // 2, height // 2)
    opponent.state.orders = opponent.state.orders + 1
end
