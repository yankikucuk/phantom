-- The script of the foothold, the test mission of the proving ground.
--
-- Blue, the player, must lead its forces through the pass in the ridge
-- and destroy the red outpost beyond it, which wins the mission. Losing the
-- construction yard loses it. Reinforcements arrive on a timer, and red
-- tanks raid the blue base at regular intervals, so a player who waits
-- too long loses the yard. Destroying the red power plant first silences
-- the outpost's gun, because the outpost needs power.
--
-- The script runs inside the simulation in Lua's deterministic mode, so it
-- uses whole numbers only. It keeps everything it must remember in
-- mission.state, which saved games keep.

local PLAYER = 1
local ENEMY = 2

-- Reinforcements come on the western road, and raiders from the north-east.
local REINFORCEMENT_SECONDS = 45
local FIRST_RAID_SECONDS = 75
local RAID_PERIOD_SECONDS = 60

-- The names in which the messages speak of the buildings.
local BUILDING_NAMES = {
    powerPlant = "The power plant",
    refinery = "The refinery",
    barracks = "The barracks",
    vehicleFactory = "The vehicle factory",
    outpost = "The outpost",
}

function mission.onStart()
    mission.state.reachedPass = false
    mission.state.raids = 0
    mission.setTitle("Foothold")
    mission.setObjective("pass", "Lead your forces through the pass in the ridge.")
    mission.setObjective("outpost", "Destroy the enemy outpost beyond the ridge.")
    mission.setObjective("yard", "Keep your construction yard standing.")
    -- The map names the open gap in the middle of the ridge "pass"; the
    -- player is shown it through the fog of war, to know where to go.
    mission.watchArea("pass")
    mission.revealArea("pass", 1)
    mission.startTimer("reinforcements", REINFORCEMENT_SECONDS)
    mission.startTimer("firstRaid", FIRST_RAID_SECONDS)
    mission.showMessage("The enemy holds the hills beyond the ridge. Take the pass.", 8)
    mission.showVideoPanel("tour")
end

function mission.onUnitEntersArea(area, unit)
    if area == "pass" and unit.owner == PLAYER and not mission.state.reachedPass then
        mission.state.reachedPass = true
        mission.completeObjective("pass")
        mission.showMessage("The pass is ours. The enemy outpost lies to the north-east.")
    end
end

-- Sends a wave of red tanks from the north-east against the blue yard.
local function raid()
    mission.state.raids = mission.state.raids + 1
    local raiders = world.createUnits(ENEMY, "tank", 38, 22, 2, 225)
    local yards = world.buildings(PLAYER)
    for _, building in ipairs(yards) do
        if building.type == "constructionYard" then
            world.attack(raiders, building.id)
            break
        end
    end
    mission.showMessage("Enemy tanks are moving on your base!")
    mission.playSound("assets/sounds/cannot.flac")
end

function mission.onTimer(name)
    if name == "reinforcements" then
        local tanks = world.createUnits(PLAYER, "tank", 1, 11, 2, 0)
        local riflemen = world.createUnits(PLAYER, "rifleman", 1, 12, 2, 0)
        world.move(tanks, 12, 11)
        world.move(riflemen, 12, 12)
        mission.showMessage("Reinforcements have arrived on the western road.")
        mission.playSound("assets/sounds/unitReady.flac", 1, 11)
    elseif name == "firstRaid" then
        raid()
        mission.startInterval("raids", RAID_PERIOD_SECONDS)
    end
end

function mission.onInterval(name)
    if name == "raids" then
        raid()
    end
end

function mission.onUnitDestroyed(unit)
    if unit.owner == ENEMY and unit.type == "outpost" then
        mission.completeObjective("outpost")
        mission.showMessage("The outpost has fallen. The ridge is yours.")
        mission.win(PLAYER)
        mission.lose(ENEMY)
    elseif unit.owner == ENEMY and unit.type == "powerPlant" then
        mission.showMessage("The enemy power plant is down. Their outpost has gone silent.")
    elseif unit.owner == PLAYER and unit.type == "constructionYard" then
        mission.failObjective("yard")
        mission.showMessage("The construction yard is lost.")
        mission.lose(PLAYER)
        mission.win(ENEMY)
    end
end

function mission.onBuildingFinished(building)
    if building.owner == PLAYER then
        local name = BUILDING_NAMES[building.type] or "The building"
        mission.showMessage(name .. " is ready.", 4)
    end
end
