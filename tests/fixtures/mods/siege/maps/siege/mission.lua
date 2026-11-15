-- The mission of the siege, which a mod brings as a Lua script.
function mission.onStart()
    mission.setTitle("Siege")
    mission.startTimer("held", 2)
end

function mission.onTimer(name)
    if name == "held" then
        mission.win(1)
    end
end
