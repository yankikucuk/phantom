-- The proving ground is the test game of the engine. It is small on
-- purpose: a few units and buildings are enough to exercise movement,
-- route finding, combat, the economy and production.
--
-- Speeds, ranges and durations are written per second and in cells, and
-- the engine converts them to ticks and to fixed point while it loads.
game = {
    title = "Proving Ground",
    ticksPerSecond = 30,

    -- The video of the videos folder that plays once before the menus, at
    -- every start of the game; Escape skips it and --no-intro leaves it out.
    intro = "tour",

    -- The front view looks north and down at the given angle, so the grid
    -- appears as squares on the screen. The projection "isometric" turns
    -- the camera by 45 degrees instead, so the grid appears as diamonds;
    -- the option --view chooses either one for a single run.
    view = { projection = "front", pitch = 45, pixelsPerCell = 32 },

    -- Each player sees only what its units and buildings see. False lets
    -- every player see the whole map; --no-fog does so for one match.
    fogOfWar = true,

    -- The sprites are rendered from the models at four times the pixels
    -- per cell and packed in three levels, at the scales four, two and one.
    -- Only the art tool phantomArt reads this table.
    sprites = { scale = 4, levels = 3 },

    -- The fonts of the interface, by role. Text is written in Chakra Petch:
    -- labels, buttons, tooltips, messages and the text of missions.
    -- Headings and numbers, such as the stock, the power and titles, are
    -- written in Oxanium. A size is in window pixels per em, and the
    -- interface may shrink a text down to the smallest size so that it
    -- fits. Letters that a role's font lacks, such as Arabic and Hebrew,
    -- come from its fallbacks, Noto Sans Arabic and Noto Sans Hebrew, tried
    -- in their order. The licences lie beside the files in assets/fonts.
    fonts = {
        text = {
            file = "assets/fonts/chakraPetchSemiBold.ttf",
            size = 14,
            smallest = 11,
            fallbacks = { "assets/fonts/notoSansArabicSemiBold.ttf", "assets/fonts/notoSansHebrewSemiBold.ttf" },
        },
        heading = {
            file = "assets/fonts/oxaniumSemiBold.ttf",
            size = 17,
            smallest = 13,
            fallbacks = { "assets/fonts/notoSansArabicSemiBold.ttf", "assets/fonts/notoSansHebrewSemiBold.ttf" },
        },
    },

    -- The definition files are run in this order, in one sandboxed state.
    definitions = {
        "definitions/terrain.lua",
        "definitions/movement.lua",
        "definitions/resources.lua",
        "definitions/rules.lua",
        "definitions/units.lua",
        "definitions/buildings.lua",
    },
}
