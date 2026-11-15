-- The sounds of the proving ground. The simulation only reports what
-- happens, and the audio plays the sounds named here, so sounds never
-- change the game. A sound is a path inside the game folder, or a list of
-- up to four paths, which are played in turn. Paths name the FLAC or WAV
-- masters; a released game, which holds only the Opus files that the
-- packaging tool makes from them, finds those in packed/ instead.
--
-- The test sounds are synthesized by tools/audio/makeTestSounds.py, so
-- they raise no licence questions; real sounds replace them later.
audio = {
    -- The sounds of each entity type: when it fires, where its projectile
    -- lands and when it dies, and the answers of a unit when it is
    -- selected, moved and sent to attack.
    types = {
        rifleman = {
            fire = "assets/sounds/rifleShot.flac",
            death = "assets/sounds/infantryDeath.flac",
            select = "assets/sounds/infantrySelect.flac",
            move = "assets/sounds/infantryMove.flac",
            attack = "assets/sounds/infantryAttack.flac",
        },
        scout = {
            fire = "assets/sounds/scoutGun.flac",
            death = "assets/sounds/vehicleExplosion.flac",
            select = "assets/sounds/vehicleSelect.flac",
            move = "assets/sounds/vehicleMove.flac",
            attack = "assets/sounds/vehicleAttack.flac",
        },
        tank = {
            fire = "assets/sounds/tankCannon.flac",
            -- The shell's landing borrows the building's explosion until the
            -- test sounds have one of their own.
            impact = "assets/sounds/buildingExplosion.flac",
            death = "assets/sounds/vehicleExplosion.flac",
            select = "assets/sounds/vehicleSelect.flac",
            move = "assets/sounds/vehicleMove.flac",
            attack = "assets/sounds/vehicleAttack.flac",
        },
        harvester = {
            death = "assets/sounds/vehicleExplosion.flac",
            select = "assets/sounds/vehicleSelect.flac",
            move = "assets/sounds/vehicleMove.flac",
        },
        outpost = {
            fire = "assets/sounds/outpostGun.flac",
            death = "assets/sounds/buildingExplosion.flac",
        },
        constructionYard = { death = "assets/sounds/buildingExplosion.flac" },
        powerPlant = { death = "assets/sounds/buildingExplosion.flac" },
        refinery = { death = "assets/sounds/buildingExplosion.flac" },
        barracks = { death = "assets/sounds/buildingExplosion.flac" },
        vehicleFactory = { death = "assets/sounds/buildingExplosion.flac" },
    },

    -- The sounds of the game itself. The announcements of finished
    -- production are heard only by the player whose production it is.
    game = {
        buildingPlaced = "assets/sounds/buildingPlaced.flac",
        buildingReady = "assets/sounds/buildingReady.flac",
        unitReady = "assets/sounds/unitReady.flac",
        click = "assets/sounds/click.flac",
        cannot = "assets/sounds/cannot.flac",
        -- The alarm of an attack borrows the refusal until the test sounds
        -- have one of their own.
        underAttack = "assets/sounds/cannot.flac",
    },

    -- The pieces of music by name. A game without battleMusic starts with
    -- the first piece and repeats it; with it, the calmest level's piece
    -- plays first. A mission can change it with mission.playMusic(name).
    music = {
        { name = "proving", file = "assets/music/proving.flac" },
        { name = "provingBattle", file = "assets/music/provingBattle.flac" },
    },

    -- Music that follows the battle around the player, until a mission
    -- chooses its music with mission.playMusic, which then holds. The
    -- battle is measured in points: each of the player's units and
    -- buildings that loses health on a tick adds `attacked`, and each shot,
    -- landing and death that the player hears within `near` cells of its
    -- forces adds `combat`; the sum halves every `halfLife` seconds. The
    -- levels go from the calmest, which plays when no other does, to the
    -- fiercest; each later level starts when the sum reaches `enter` and
    -- gives way to a calmer one when the sum has stayed below `leave` for
    -- `linger` seconds. A level plays its pieces in turn, one each time it
    -- starts.
    battleMusic = {
        attacked = 2,
        combat = 1,
        near = 12,
        halfLife = 8,
        levels = {
            { music = { "proving" } },
            { music = { "provingBattle" }, enter = 40, leave = 15, linger = 15 },
        },
    },
}
