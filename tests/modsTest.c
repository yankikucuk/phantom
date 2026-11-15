/*
 * Tests the mods of a run on the test game: a mod's definition files
 * change the game's tables and the definitions hash, a mod's map with its
 * Lua mission and a mod's Lua opponent play in matches, mods load only in
 * the order of their requirements and only where the game opens their
 * parts, a manifest that lists a missing file is refused, a packed .phm
 * unpacks into the same mod, a mod's Lua behaviours act on the world and
 * go through saved games, and a mod's assets are found before the game's.
 */

#include "strategy/data/mods.h"
#include "check.h"
#include "phantom/game.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/match/match.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODS PHANTOM_FIXTURE_FOLDER "/mods"

static const uint32_t ALL_PARTS = PHANTOM_MOD_DEFINITIONS | PHANTOM_MOD_MAPS |
                                  PHANTOM_MOD_MISSIONS | PHANTOM_MOD_OPPONENTS |
                                  PHANTOM_MOD_BEHAVIOURS;

static ModSet mods;

/* The content folders of the game alone, without any mod. */
static const ContentFolders* testContentOfGame(void) {
    static ContentFolders content;
    content = contentOfGame(PHANTOM_GAME_FOLDER);
    return &content;
}

/* Loads the mods of the paths with every part open, and checks that it works. */
static void loadAll(const char* const* paths, uint32_t count) {
    char error[512];
    bool loaded =
        modsLoad(&mods, paths, count, PHANTOM_TEST_OUTPUT "/mods", ALL_PARTS, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
}

/* Tells whether loading the mods fails with a reason that holds the text. */
static bool refused(const char* const* paths, uint32_t count, uint32_t parts, const char* text) {
    char error[512];
    ModSet other;
    if (modsLoad(&other, paths, count, PHANTOM_TEST_OUTPUT "/mods", parts, error, sizeof error)) {
        return false;
    }
    if (strstr(error, text) == NULL) {
        fprintf(stderr, "modsTest: unexpected reason: %s\n", error);
        return false;
    }
    return other.count == 0;
}

static Match* startMatch(MatchSettings settings) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    bool started = matchStart(match, &settings);
    if (!started) {
        fprintf(stderr, "%s\n", match->error);
    }
    CHECK(started);
    return match;
}

static void endMatch(Match* match) {
    CHECK(matchEnd(match));
    free(match);
}

static Fixed tankHealth(const GameDefinitions* definitions) {
    int32_t tank = definitionsFindEntityType(definitions, "tank");
    CHECK(tank >= 0);
    return definitions->entityTypes[tank].health.maximum;
}

static void testDefinitionsChange(void) {
    const char* const heavy[] = {MODS "/heavyTanks", MODS "/needsHeavy"};
    loadAll(heavy, 2);
    CHECK(mods.count == 2 && mods.mods[0].parts == PHANTOM_MOD_DEFINITIONS);
    static GameDefinitions plain;
    static GameDefinitions modded;
    char error[512];
    CHECK(definitionsLoad(PHANTOM_GAME_FOLDER, &plain, error, sizeof error));
    CHECK(definitionsLoadForGame(PHANTOM_GAME_FOLDER, NULL, &mods, &modded, error, sizeof error));
    CHECK(tankHealth(&plain) == 300 * FIXED_ONE);
    CHECK(tankHealth(&modded) == 1000 * FIXED_ONE);
    CHECK(definitionsHash(&plain) != definitionsHash(&modded));

    /* A requirement must come first, and a mod comes only once. */
    const char* const reversed[] = {MODS "/needsHeavy", MODS "/heavyTanks"};
    CHECK(refused(reversed, 2, ALL_PARTS, "requires heavyTanks, which must be given before it"));
    const char* const twice[] = {MODS "/heavyTanks", MODS "/heavyTanks"};
    CHECK(refused(twice, 2, ALL_PARTS, "given twice"));
}

static void testPermissions(void) {
    const char* const heavy[] = {MODS "/heavyTanks"};
    CHECK(refused(heavy, 1, 0, "lets no mod change it"));
    CHECK(refused(heavy, 1, PHANTOM_MOD_MAPS, "changes definitions, which this game keeps closed"));
    const char* const siege[] = {MODS "/siege"};
    CHECK(refused(siege, 1, PHANTOM_MOD_MAPS, "changes missions"));
    const char* const missing[] = {MODS "/missingFile"};
    CHECK(refused(missing, 1, ALL_PARTS, "a file that mod.lua lists is missing"));
    const char* const tooNew[] = {MODS "/tooNew"};
    CHECK(refused(tooNew, 1, ALL_PARTS, "it needs version 99 of the Lua interfaces"));
}

/* The siege's map comes from its mod, and so does its Lua mission, which blue wins. */
static void testModMapAndMission(void) {
    const char* const siege[] = {MODS "/siege"};
    loadAll(siege, 1);
    CHECK(mods.mods[0].parts == (PHANTOM_MOD_MAPS | PHANTOM_MOD_MISSIONS));
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER, .mods = &mods, .missionName = "siege", .seed = 4};
    Match* match = startMatch(settings);
    CHECK(strcmp(match->map.title, "The Siege") == 0);
    for (uint32_t tick = 0; tick < 90 && !matchMissionOver(match); tick++) {
        matchStep(match);
    }
    const MissionStatus* status = matchMissionStatus(match);
    CHECK(status->over && status->outcomes[0] == MISSION_WON);
    endMatch(match);
}

/* The rusher comes from its mod and plays without an error. */
static void testModOpponent(void) {
    const char* const rusher[] = {MODS "/rusher"};
    loadAll(rusher, 1);
    MatchSettings settings = {.gameFolder = PHANTOM_GAME_FOLDER,
                              .mods = &mods,
                              .mapName = "skirmish",
                              .seed = 4,
                              .opponentCount = 1};
    settings.opponents[0] = (MatchOpponent){1, "rusher", OPPONENT_NORMAL};
    Match* match = startMatch(settings);
    for (uint32_t tick = 0; tick < 120; tick++) {
        matchStep(match);
    }
    CHECK(opponentErrorCount(match->opponents[0]) == 0);
    endMatch(match);
}

/* A mod packed into a .phm unpacks into the same mod, with the same hash. */
static void testPacking(void) {
    const char* const folder[] = {MODS "/siege"};
    loadAll(folder, 1);
    uint64_t hash = mods.mods[0].hash;
    const char* file = PHANTOM_TEST_OUTPUT "/siege.phm";
    char error[512];
    CHECK(modsPack(MODS "/siege", file, error, sizeof error));
    const char* const packed[] = {file};
    loadAll(packed, 1);
    CHECK(strcmp(mods.mods[0].name, "siege") == 0 && mods.mods[0].hash == hash);
    CHECK(strstr(mods.mods[0].folder, PHANTOM_TEST_OUTPUT "/mods/") == mods.mods[0].folder);
    const char* const missing[] = {MODS "/missingFile"};
    CHECK(!modsPack(missing[0], PHANTOM_TEST_OUTPUT "/broken.phm", error, sizeof error));
}

/* Returns the first rifleman of the first player, wounded down to the health. */
static Handle woundRifleman(Match* match, int32_t health) {
    int32_t rifleman = definitionsFindEntityType(&match->definitions, "rifleman");
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        if (worldEntity(&match->world, poolHandleAt(&match->world.entities, index)) != NULL &&
            match->world.entityTypes[index] == rifleman && match->world.owners[index] == 0) {
            match->world.healths[index] = fixedFromInt(health);
            return poolHandleAt(&match->world.entities, index);
        }
    }
    CHECK(false);
    return HANDLE_NONE;
}

static Fixed healthOf(const Match* match, Handle entity) {
    return match->world.healths[handleIndex(entity)];
}

/*
 * The regeneration mod's riflemen heal themselves in Lua, at most twice,
 * and a game saved between the heals goes on exactly like the original.
 */
static void testBehaviours(void) {
    const char* const regeneration[] = {MODS "/regeneration"};
    loadAll(regeneration, 1);
    CHECK(mods.mods[0].parts == (PHANTOM_MOD_DEFINITIONS | PHANTOM_MOD_BEHAVIOURS));
    MatchSettings settings = {
        .gameFolder = PHANTOM_GAME_FOLDER, .mods = &mods, .mapName = "crossing", .seed = 6};
    Match* match = startMatch(settings);
    Handle rifleman = woundRifleman(match, 10);
    for (uint32_t tick = 0; tick < 35; tick++) {
        matchStep(match);
    }
    CHECK(healthOf(match, rifleman) == fixedFromInt(15));
    const char* path = PHANTOM_TEST_OUTPUT "/behaviours.phs";
    char error[512];
    CHECK(matchSave(match, path, NULL, error, sizeof error));
    for (uint32_t tick = 0; tick < 90; tick++) {
        matchStep(match);
    }
    CHECK(healthOf(match, rifleman) == fixedFromInt(20));
    CHECK(behavioursErrorCount(match->behaviours) == 0);
    uint64_t hash = worldHash(&match->world);
    uint32_t endTick = match->world.tick;

    MatchSettings loading = {.gameFolder = PHANTOM_GAME_FOLDER, .mods = &mods, .loadPath = path};
    Match* loaded = startMatch(loading);
    while (loaded->world.tick < endTick) {
        matchStep(loaded);
    }
    CHECK(healthOf(loaded, rifleman) == fixedFromInt(20));
    CHECK(worldHash(&loaded->world) == hash);
    endMatch(loaded);
    endMatch(match);

    /* Without the mod the saved game is another game. */
    MatchSettings plain = {.gameFolder = PHANTOM_GAME_FOLDER, .loadPath = path};
    Match* refusedMatch = calloc(1, sizeof *refusedMatch);
    CHECK(refusedMatch != NULL && !matchStart(refusedMatch, &plain));
    free(refusedMatch);

    /* A behaviour that names a slot that does not exist stops the match with the reason. */
    const char* const bad[] = {MODS "/badBehaviour"};
    loadAll(bad, 1);
    settings.mods = &mods;
    Match* broken = calloc(1, sizeof *broken);
    CHECK(broken != NULL && !matchStart(broken, &settings));
    CHECK(strstr(broken->error, "slot must be") != NULL);
    free(broken);
    CHECK(refused(regeneration, 1, PHANTOM_MOD_DEFINITIONS, "changes behaviours"));
}

/*
 * The desertLook mod brings assets: its own files come from its folder,
 * the game's from the game's, and its terrain set paints with both. A
 * packed .phm carries the assets too.
 */
static void testAssets(void) {
    const char* const desert[] = {MODS "/desertLook"};
    loadAll(desert, 1);
    CHECK(mods.mods[0].assetCount == 4);
    ContentFolders content = modsContent(&mods, PHANTOM_GAME_FOLDER);
    CHECK(content.count == 2);
    CHECK(strcmp(contentFolderOf(&content, "textures/sand.png"), mods.mods[0].folder) == 0);
    CHECK(strcmp(contentFolderOf(&content, "textures/grassyGround.png"), PHANTOM_GAME_FOLDER) == 0);
    CHECK(strcmp(contentFolderOf(&content, "sprites/front/index.lua"), mods.mods[0].folder) == 0);
    char path[CONTENT_PATH_CAPACITY];
    CHECK(contentPath(&content, "textures/missing.png", path, sizeof path));
    CHECK(strcmp(path, PHANTOM_GAME_FOLDER "/textures/missing.png") == 0);

    static GameDefinitions definitions;
    char error[512];
    CHECK(definitionsLoadForGame(PHANTOM_GAME_FOLDER, NULL, &mods, &definitions, error,
                                 sizeof error));
    CHECK(definitionsFindEntityType(&definitions, "sandRover") >= 0);
    TerrainSet set;
    CHECK(definitionsLoadTerrainSet(&content, "desert", &definitions, &set, error, sizeof error));
    CHECK(strcmp(set.materials[0].texture, "textures/sand.png") == 0);
    CHECK(!definitionsLoadTerrainSet(testContentOfGame(), "desert", &definitions, &set, error,
                                     sizeof error));

    const char* file = PHANTOM_TEST_OUTPUT "/desertLook.phm";
    CHECK(modsPack(MODS "/desertLook", file, error, sizeof error));
    const char* const packed[] = {file};
    loadAll(packed, 1);
    content = modsContent(&mods, PHANTOM_GAME_FOLDER);
    CHECK(strcmp(contentFolderOf(&content, "sprites/front/colorPage1Scale1.png"),
                 mods.mods[0].folder) == 0);
    CHECK(strcmp(contentFolderOf(&content, "terrain/desert.lua"), mods.mods[0].folder) == 0);

    /* An asset that the manifest lists must be there. */
    const char* const missing[] = {MODS "/missingAsset"};
    CHECK(refused(missing, 1, ALL_PARTS, "a file that mod.lua lists is missing"));
}

int main(void) {
    testAssets();
    testBehaviours();
    testDefinitionsChange();
    testPermissions();
    testModMapAndMission();
    testModOpponent();
    testPacking();
    return EXIT_SUCCESS;
}
