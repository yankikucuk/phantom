-- The standard computer opponent of the proving ground. It builds its base
-- in a fixed order, keeps its harvesters working and its power up, trains
-- an army, defends its base and attacks in waves once its army is large
-- enough, and it builds again whatever it loses.
--
-- The opponent runs inside the simulation, so it must decide the same way
-- on every machine: it uses whole numbers only, walks lists in their given
-- order instead of pairs(), and keeps everything that changes between two
-- thoughts in opponent.state, which saved games hold. The tables below are
-- constants, read from the definitions once, so they need no saving.
--
-- The engine calls opponent.onThink() every half second; the Lua interface
-- is listed at the top of src/strategy/opponent/opponentApi.c.

local RESOURCE = "ore"

-- The difficulty changes how often the opponent acts on its thoughts, how
-- long it waits before its first attack, how large an army it waits for,
-- how many defences it builds and how much money it keeps back for its
-- base. Courage compares the army's firepower with the enemy's around the
-- target, in percent: an army attacks only when its firepower times 100 is
-- at least the enemy's times the courage, so an easy opponent attacks even
-- when it is weaker, while a hard one waits until it is clearly stronger,
-- and only a hard one pulls a losing wave back home.
local LEVELS = {
    easy = { actEvery = 4, firstWaveSeconds = 300, waveSize = 10, defences = 1, reserve = 600,
             courage = 50, retreats = false },
    normal = { actEvery = 2, firstWaveSeconds = 240, waveSize = 12, defences = 2, reserve = 300,
               courage = 100, retreats = false },
    hard = { actEvery = 1, firstWaveSeconds = 180, waveSize = 12, defences = 3, reserve = 300,
             courage = 150, retreats = true },
}
local level = LEVELS[opponent.difficulty]

-- The base in the order in which it is built: each entry asks for at least
-- this many buildings of the type, so lost buildings are built again.
local BASE_PLAN = {
    { type = "powerPlant", count = 1 },
    { type = "barracks", count = 1 },
    { type = "refinery", count = 1 },
    { type = "powerPlant", count = 2 },
    { type = "vehicleFactory", count = 1 },
    { type = "outpost", count = level.defences },
    { type = "powerPlant", count = 3 },
}

-- The units of the army, the strongest first, by the factory that trains them.
local ARMY = {
    vehicleFactory = { "tank", "scout" },
    barracks = { "rifleman" },
}

-- Enemies this close to the middle of the base count as an attack on it.
local BASE_RADIUS = 12
-- The opponent builds within this many cells of the middle of its base.
local BUILD_REACH = 14

local typeInfo = {}
local function info(name)
    if typeInfo[name] == nil then
        typeInfo[name] = world.typeInfo(name)
    end
    return typeInfo[name]
end

local function costOf(name)
    return info(name).cost[RESOURCE] or 0
end

local function squaredDistance(x1, y1, x2, y2)
    return (x1 - x2) * (x1 - x2) + (y1 - y2) * (y1 - y2)
end

-- Sorts the player's own entities into what the thought needs.
local function survey()
    local base = { counts = {}, army = {}, harvesters = {}, factories = {} }
    for _, unit in ipairs(world.myUnits()) do
        base.counts[unit.type] = (base.counts[unit.type] or 0) + 1
        local kind = info(unit.type)
        if unit.type == "constructionYard" and base.yard == nil then
            base.yard = unit
        elseif kind.harvester then
            base.harvesters[#base.harvesters + 1] = unit
        elseif kind.armed and kind.moves then
            base.army[#base.army + 1] = unit
        end
    end
    for _, factory in ipairs(world.factories()) do
        base.factories[#base.factories + 1] = factory
        for _, queued in ipairs(factory.queue) do
            base.counts[queued] = (base.counts[queued] or 0) + 1
        end
    end
    return base
end

local function stock()
    return world.resources()[RESOURCE] or 0
end

-- Places every finished building near the middle of the base.
local function placeFinished(base)
    for _, factory in ipairs(base.factories) do
        local waiting = factory.queue[1]
        if factory.ready and waiting ~= nil then
            local x, y = world.findPlacement(waiting, base.x, base.y, BUILD_REACH)
            if x ~= nil then
                world.place(waiting, x, y)
            end
        end
    end
end

-- Tells whether the yard is busy, because it builds one building at a time.
local function yardBusy(base)
    for _, factory in ipairs(base.factories) do
        if factory.type == "constructionYard" and #factory.queue > 0 then
            return true
        end
    end
    return false
end

-- Builds the first building of the plan that the base lacks, power first when it runs short.
local function buildBase(base)
    if base.yard == nil or yardBusy(base) then
        return
    end
    local made, used = world.power()
    if used >= made and world.canProduce("powerPlant") then
        world.produce("powerPlant")
        return
    end
    for _, entry in ipairs(BASE_PLAN) do
        if (base.counts[entry.type] or 0) < entry.count then
            if world.canProduce(entry.type) and stock() >= costOf(entry.type) then
                world.produce(entry.type)
            end
            return
        end
    end
end

-- Keeps one harvester for every refinery, and sends idle harvesters back to work.
local function keepHarvesting(base)
    local refineries = base.counts["refinery"] or 0
    if (base.counts["harvester"] or 0) < refineries and world.canProduce("harvester")
        and stock() >= costOf("harvester") then
        world.produce("harvester")
    end
    for _, harvester in ipairs(base.harvesters) do
        if not harvester.moving then
            local x, y = world.nearestResource(harvester.x, harvester.y, RESOURCE)
            if x ~= nil then
                world.harvest({ harvester.id }, x, y)
            end
        end
    end
end

-- Trains the strongest unit each idle factory can afford, keeping money back for the base.
local function trainArmy(base)
    local reserve = base.planDone and 0 or level.reserve
    for _, factory in ipairs(base.factories) do
        local choices = ARMY[factory.type]
        if choices ~= nil and #factory.queue == 0 then
            for _, unit in ipairs(choices) do
                if world.canProduce(unit) and stock() >= costOf(unit) + reserve then
                    world.produce(unit)
                    break
                end
            end
        end
    end
end

-- Returns the enemy nearest to the cell among those the filter accepts, or nil.
local function nearestEnemy(enemies, x, y, accept)
    local best, bestDistance = nil, nil
    for _, enemy in ipairs(enemies) do
        if accept(enemy) then
            local distance = squaredDistance(x, y, enemy.x, enemy.y)
            if bestDistance == nil or distance < bestDistance then
                best, bestDistance = enemy, distance
            end
        end
    end
    return best
end

local function idleIds(units)
    local ids = {}
    for _, unit in ipairs(units) do
        if not unit.moving and not unit.hasTarget then
            ids[#ids + 1] = unit.id
        end
    end
    return ids
end

-- Sends the army that is not on a wave against enemies inside the base. It
-- returns true when the base is under attack.
local function defend(base, enemies)
    if world.threat(base.x, base.y, BASE_RADIUS) == 0 then
        return false
    end
    local limit = BASE_RADIUS * BASE_RADIUS
    local intruder = nearestEnemy(enemies, base.x, base.y, function(enemy)
        return squaredDistance(base.x, base.y, enemy.x, enemy.y) <= limit
    end)
    if intruder == nil then
        return false
    end
    local guards = {}
    for _, unit in ipairs(base.army) do
        if not opponent.state.wave.members[unit.id] and not unit.hasTarget then
            guards[#guards + 1] = unit.id
        end
    end
    world.attack(guards, intruder.id)
    return true
end

-- The wave's members that still live, as a list of units.
local function waveMembers(base)
    local members = {}
    for _, unit in ipairs(base.army) do
        if opponent.state.wave.members[unit.id] then
            members[#members + 1] = unit
        end
    end
    return members
end

local function middleOf(units)
    local x, y = 0, 0
    for _, unit in ipairs(units) do
        x, y = x + unit.x, y + unit.y
    end
    return x // #units, y // #units
end

local function firepowerOf(units)
    local total = 0
    for _, unit in ipairs(units) do
        total = total + info(unit.type).firepower
    end
    return total
end

-- Enemy firepower within this many cells of a target counts against an attack on it.
local TARGET_RADIUS = 6

-- Tells whether the units are strong enough, by the level's courage, against the enemy around the cell.
local function strongEnough(units, x, y)
    return firepowerOf(units) * 100 >= world.threat(x, y, TARGET_RADIUS) * level.courage
end

local function idsOf(units)
    local ids = {}
    for _, unit in ipairs(units) do
        ids[#ids + 1] = unit.id
    end
    return ids
end

-- Chooses the next target near the cell: the nearest enemy building, or else the nearest enemy.
local function chooseTarget(enemies, x, y)
    return nearestEnemy(enemies, x, y, function(enemy) return enemy.building end)
        or nearestEnemy(enemies, x, y, function() return true end)
end

-- Under the fog of war the opponent sees only what its units see, so it
-- remembers the enemy buildings it has seen, forgets one once it sees the
-- place empty, and sends its waves to a remembered building or, knowing
-- none, to explore the places it has never seen, farthest from home first.
local SCOUT_STEP = 6

local function remember(enemies)
    local known = {}
    for _, entry in ipairs(opponent.state.known or {}) do
        if world.unit(entry.id) ~= nil or not world.seen(entry.x, entry.y) then
            known[#known + 1] = entry
        end
    end
    for _, enemy in ipairs(enemies) do
        if enemy.building then
            local fresh = true
            for _, entry in ipairs(known) do
                if entry.id == enemy.id then
                    entry.x, entry.y, fresh = enemy.x, enemy.y, false
                end
            end
            if fresh then
                known[#known + 1] = { id = enemy.id, x = enemy.x, y = enemy.y }
            end
        end
    end
    opponent.state.known = known
end

-- Returns a place to send a wave when no enemy is in sight: the remembered
-- building nearest to the base, or the unexplored place farthest from it.
local function chooseDestination(base)
    local best, bestDistance = nil, nil
    for _, entry in ipairs(opponent.state.known or {}) do
        local distance = squaredDistance(base.x, base.y, entry.x, entry.y)
        if bestDistance == nil or distance < bestDistance then
            best, bestDistance = { x = entry.x, y = entry.y }, distance
        end
    end
    if best ~= nil then
        return best
    end
    local width, height = world.mapSize()
    for y = SCOUT_STEP // 2, height - 1, SCOUT_STEP do
        for x = SCOUT_STEP // 2, width - 1, SCOUT_STEP do
            if not world.explored(x, y) then
                local distance = squaredDistance(base.x, base.y, x, y)
                if bestDistance == nil or distance > bestDistance then
                    best, bestDistance = { x = x, y = y }, distance
                end
            end
        end
    end
    return best
end

-- Starts a wave once the army is large enough and strong enough for its target.
local function startWave(base, enemies)
    local wave = opponent.state.wave
    local waited = opponent.tick() >= level.firstWaveSeconds * opponent.ticksPerSecond
    if not waited or #base.army < level.waveSize then
        return
    end
    local target = chooseTarget(enemies, base.x, base.y)
    local destination = target == nil and chooseDestination(base) or nil
    if target == nil and destination == nil then
        return
    end
    if target ~= nil and not strongEnough(base.army, target.x, target.y) then
        return
    end
    wave.members = {}
    for _, unit in ipairs(base.army) do
        wave.members[unit.id] = true
    end
    wave.count = (wave.count or 0) + 1
    if target ~= nil then
        wave.target, wave.destination = target.id, nil
        world.attack(idsOf(base.army), target.id)
    else
        wave.target, wave.destination = nil, destination
        world.move(idsOf(base.army), destination.x, destination.y)
    end
end

-- Leads a running wave from target to target, and pulls it home when it is losing and may retreat.
local function leadWave(base, enemies, members)
    local wave = opponent.state.wave
    local x, y = middleOf(members)
    if level.retreats and not strongEnough(members, x, y) then
        world.move(idsOf(members), base.x, base.y)
        wave.members = {}
        wave.target = nil
        return
    end
    if wave.target == nil or world.unit(wave.target) == nil then
        local target = chooseTarget(enemies, x, y)
        wave.target = target and target.id or nil
        if target ~= nil then
            wave.destination = nil
            world.attack(idsOf(members), target.id)
            return
        end
        -- Nothing in sight: go on to the destination, or choose the next one once there.
        local idle = idleIds(members)
        if wave.destination == nil or #idle == #members then
            wave.destination = chooseDestination(base)
        end
        if wave.destination ~= nil then
            world.move(idle, wave.destination.x, wave.destination.y)
        end
    else
        world.attack(idleIds(members), wave.target)
    end
end

local function attack(base, enemies)
    local members = waveMembers(base)
    if #members == 0 then
        opponent.state.wave.members = {}
        startWave(base, enemies)
    else
        leadWave(base, enemies, members)
    end
end

function opponent.onStart()
    opponent.state.thoughts = 0
    opponent.state.wave = { members = {} }
end

function opponent.onThink()
    local state = opponent.state
    state.thoughts = state.thoughts + 1
    if state.thoughts % level.actEvery ~= 0 then
        return
    end
    local base = survey()
    if base.yard ~= nil then
        base.x, base.y = base.yard.x, base.yard.y
    elseif #base.factories > 0 then
        base.x, base.y = base.factories[1].x, base.factories[1].y
    else
        base.x, base.y = 0, 0
    end
    base.planDone = true
    for _, entry in ipairs(BASE_PLAN) do
        if (base.counts[entry.type] or 0) < entry.count then
            base.planDone = false
        end
    end
    placeFinished(base)
    buildBase(base)
    keepHarvesting(base)
    trainArmy(base)
    local enemies = world.enemies()
    remember(enemies)
    if not defend(base, enemies) then
        attack(base, enemies)
    end
end
