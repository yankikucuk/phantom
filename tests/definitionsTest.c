/*
 * Loads the definitions of the proving ground and checks that every value
 * arrives in the C structures with the right conversion: numbers to fixed
 * point, speeds and turn rates to amounts per tick, and cooldowns to
 * ticks. A broken game must be rejected with a message that names the
 * cause.
 */

#include "check.h"
#include "strategy/data/definitionsLoader.h"

#include <stdio.h>
#include <string.h>

static const EntityDefinition* findType(const GameDefinitions* definitions, const char* name) {
    int32_t index = definitionsFindEntityType(definitions, name);
    CHECK(index >= 0);
    return &definitions->entityTypes[index];
}

static void loadProvingGround(GameDefinitions* definitions) {
    char error[256];
    bool loaded = definitionsLoad(PHANTOM_GAME_FOLDER, definitions, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
}

static void testGameSettings(void) {
    GameDefinitions definitions;
    loadProvingGround(&definitions);
    CHECK(strcmp(definitions.title, "Proving Ground") == 0);
    /* The intro only plays, so naming another one leaves the definitions hash alone. */
    CHECK(strcmp(definitions.introVideo, "tour") == 0);
    uint64_t hash = definitionsHash(&definitions);
    snprintf(definitions.introVideo, sizeof definitions.introVideo, "%s", "other");
    CHECK(definitionsHash(&definitions) == hash);
    CHECK(definitions.ticksPerSecond == 30);
    CHECK(definitions.view.projection == VIEW_FRONT);
    CHECK(definitions.view.pitchDegrees == 45 && definitions.view.pixelsPerCell == 32);
    const FontDefinition* text = &definitions.fonts[FONT_ROLE_TEXT];
    const FontDefinition* heading = &definitions.fonts[FONT_ROLE_HEADING];
    CHECK(strcmp(text->file, "assets/fonts/chakraPetchSemiBold.ttf") == 0);
    CHECK(text->size == 14 && text->smallest == 11);
    CHECK(strcmp(heading->file, "assets/fonts/oxaniumSemiBold.ttf") == 0);
    CHECK(heading->size == 17 && heading->smallest == 13);
    CHECK(text->fallbackCount == 2 && heading->fallbackCount == 2);
    CHECK(strcmp(text->fallbacks[0], "assets/fonts/notoSansArabicSemiBold.ttf") == 0);
    CHECK(strcmp(heading->fallbacks[1], "assets/fonts/notoSansHebrewSemiBold.ttf") == 0);
}

static void testTerrainAndMovementClasses(void) {
    GameDefinitions definitions;
    loadProvingGround(&definitions);
    CHECK(definitions.terrainClassCount == 3 && definitions.movementClassCount == 3);
    int32_t ground = definitionsFindTerrainClass(&definitions, "ground");
    int32_t rock = definitionsFindTerrainClass(&definitions, "rock");
    int32_t cliff = definitionsFindTerrainClass(&definitions, "cliff");
    CHECK(ground == 0 && rock == 1 && cliff == 2);

    const MovementClass* foot = &definitions.movementClasses[0];
    const MovementClass* wheeled = &definitions.movementClasses[1];
    CHECK(strcmp(foot->name, "foot") == 0 && strcmp(wheeled->name, "wheeled") == 0);
    CHECK(foot->costs[ground] == FIXED_ONE && foot->costs[rock] == 2 * FIXED_ONE);
    CHECK(foot->costs[cliff] == 0);
    CHECK(wheeled->costs[ground] == FIXED_ONE && wheeled->costs[rock] == 0);
    const MovementClass* tracked = &definitions.movementClasses[2];
    CHECK(strcmp(tracked->name, "tracked") == 0 && tracked->costs[rock] == 3 * FIXED_ONE);
}

static void testUnitConversion(void) {
    GameDefinitions definitions;
    loadProvingGround(&definitions);
    CHECK(definitions.entityTypeCount == 10);
    const EntityDefinition* rifleman = findType(&definitions, "rifleman");
    uint32_t expected = COMPONENT_MOVEMENT | COMPONENT_WEAPON | COMPONENT_HEALTH | COMPONENT_SIGHT;
    CHECK(rifleman->components == expected);
    /* 0.3 cells is 19660.8 steps, which rounds to the nearest step. */
    CHECK(rifleman->radius == 19661);
    CHECK(rifleman->movement.movementClass == 0);
    /* 1.5 cells per second at 30 ticks per second is 1/20 of a cell per tick. */
    CHECK(rifleman->movement.speed == FIXED_ONE / 20);
    /* 720 degrees per second is 2/30 of a turn per tick, or 4369 steps. */
    CHECK(rifleman->movement.turnRate == 4369);
    CHECK(rifleman->weapon.range == 3 * FIXED_ONE + FIXED_ONE / 2);
    CHECK(rifleman->weapon.damage == 6 * FIXED_ONE);
    CHECK(rifleman->weapon.cooldownTicks == 36);
    CHECK(rifleman->health.maximum == 60 * FIXED_ONE);
    CHECK(rifleman->sight.range == 6 * FIXED_ONE);
    /* The rifleman has a sprite, so it lost its placeholder and falls back to the default body. */
    CHECK(strcmp(rifleman->sprite, "rifleman") == 0);
    CHECK(rifleman->placeholder == PLACEHOLDER_BODY);

    const EntityDefinition* scout = findType(&definitions, "scout");
    CHECK(scout->movement.movementClass == 1);
    CHECK(scout->weapon.cooldownTicks == 24);

    const EntityDefinition* outpost = findType(&definitions, "outpost");
    CHECK((outpost->components & COMPONENT_MOVEMENT) == 0);
    CHECK(outpost->components & COMPONENT_BUILDING);
    CHECK(outpost->components & COMPONENT_WEAPON);
    CHECK(outpost->building.width == 2 && outpost->building.height == 2);
    CHECK(outpost->building.needsPower && !findType(&definitions, "barracks")->building.needsPower);
    CHECK(outpost->weapon.cooldownTicks == 45);
    CHECK(outpost->placeholder == PLACEHOLDER_BLOCK && strcmp(outpost->sprite, "outpost") == 0);
    CHECK(scout->placeholder == PLACEHOLDER_BODY && scout->sprite[0] == '\0');

    /* The tank aims with a turret that turns 150 degrees per second, five per tick. */
    const EntityDefinition* tank = findType(&definitions, "tank");
    CHECK(tank->components & COMPONENT_TURRET);
    CHECK(tank->turret.turnRate == 910);
    CHECK(tank->movement.movementClass == 2 && strcmp(tank->sprite, "tank") == 0);
    CHECK((rifleman->components & COMPONENT_TURRET) == 0);
}

static EntityTypeSet setOf(const GameDefinitions* definitions, const char* name) {
    return (EntityTypeSet)1 << definitionsFindEntityType(definitions, name);
}

/*
 * The resources, the rules and the parts of the economy arrive with their
 * conversions: rates per second become rates per tick, times become ticks,
 * and the names of producers, prerequisites and free units become sets
 * and numbers of entity types.
 */
static void testEconomy(void) {
    GameDefinitions definitions;
    loadProvingGround(&definitions);
    CHECK(definitions.resourceCount == 1 && strcmp(definitions.resources[0].name, "ore") == 0);
    CHECK(definitions.resources[0].startingStock == 5000 && definitions.resources[0].red == 222);
    CHECK(strcmp(definitions.resources[0].label, "Ore") == 0);
    CHECK(definitions.terrainClasses[0].buildable && !definitions.terrainClasses[1].buildable);
    const GameRules* rules = &definitions.rules;
    CHECK(rules->placementDistance == 2 && rules->sellShare == FIXED_ONE / 2);
    CHECK(rules->shortageSpeed == FIXED_ONE / 2 && rules->repairShare == FIXED_ONE / 4);
    /* A twentieth of the health per second is a six-hundredth per tick. */
    CHECK(rules->repairPerTick == fixedDivide(3277, 30 * FIXED_ONE));

    const EntityDefinition* harvester = findType(&definitions, "harvester");
    CHECK(harvester->components & COMPONENT_HARVESTER);
    CHECK(harvester->harvester.capacity == 500 && harvester->harvester.resource == 0);
    CHECK(harvester->harvester.gatherPerTick == fixedDivide(50 * FIXED_ONE, 30 * FIXED_ONE));
    CHECK(harvester->build.cost[0] == 1200 && harvester->build.ticks == 450);
    CHECK(harvester->build.producers == setOf(&definitions, "vehicleFactory"));
    CHECK(harvester->build.prerequisites == setOf(&definitions, "refinery"));
    CHECK(strcmp(harvester->label, "Harvester") == 0);

    const EntityDefinition* refinery = findType(&definitions, "refinery");
    CHECK(refinery->components & COMPONENT_REFINERY && refinery->refinery.accepts == 1);
    CHECK(refinery->building.power == -30 && refinery->building.hasFreeUnit);
    CHECK(refinery->building.freeUnit == definitionsFindEntityType(&definitions, "harvester"));
    CHECK(refinery->build.producers == setOf(&definitions, "constructionYard"));

    const EntityDefinition* yard = findType(&definitions, "constructionYard");
    CHECK(yard->components & COMPONENT_FACTORY && yard->factory.queueLength == 5);
    CHECK(yard->buildable && yard->build.producers == 0);
    CHECK(findType(&definitions, "powerPlant")->building.power == 100);
    CHECK(findType(&definitions, "powerPlant")->building.powerFollowsHealth);
    CHECK(!refinery->building.powerFollowsHealth);
    const EntityDefinition* rifleman = findType(&definitions, "rifleman");
    CHECK(rifleman->build.producers == setOf(&definitions, "barracks"));
    CHECK(rifleman->build.prerequisites == 0 && rifleman->build.ticks == 120);
}

static void testHashIsStable(void) {
    GameDefinitions first;
    GameDefinitions second;
    loadProvingGround(&first);
    loadProvingGround(&second);
    CHECK(definitionsHash(&first) == definitionsHash(&second));
    second.entityTypes[0].weapon.damage++;
    CHECK(definitionsHash(&first) != definitionsHash(&second));
    second = first;
    second.entityTypes[0].build.cost[0]++;
    CHECK(definitionsHash(&first) != definitionsHash(&second));
    second = first;
    second.rules.sellShare++;
    CHECK(definitionsHash(&first) != definitionsHash(&second));
    /* Power that follows health joins the hash, but only where a building turns it on. */
    second = first;
    second.entityTypes[definitionsFindEntityType(&first, "powerPlant")]
        .building.powerFollowsHealth = false;
    CHECK(definitionsHash(&first) != definitionsHash(&second));
}

/*
 * Units inherit from their bases: tables of named fields merge field by
 * field, lists replace the base's whole, and the abstract template is no
 * unit of the game.
 */
static void testInheritance(void) {
    static GameDefinitions definitions;
    char error[256];
    bool loaded =
        definitionsLoad(PHANTOM_FIXTURE_FOLDER "/inherited", &definitions, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    CHECK(definitionsFindEntityType(&definitions, "soldier") < 0);
    int32_t archer = definitionsFindEntityType(&definitions, "archer");
    int32_t scout = definitionsFindEntityType(&definitions, "scoutArcher");
    CHECK(archer >= 0 && scout >= 0);
    const EntityDefinition* archerType = &definitions.entityTypes[archer];
    const EntityDefinition* scoutType = &definitions.entityTypes[scout];
    CHECK(archerType->weapon.damage == 7 * FIXED_ONE && archerType->weapon.range == 2 * FIXED_ONE);
    CHECK(archerType->health.maximum == 50 * FIXED_ONE && archerType->radius > 0);
    CHECK(scoutType->weapon.damage == 7 * FIXED_ONE && scoutType->weapon.range == 4 * FIXED_ONE);
    /* The scout's cost merges with the archer's, and its producers replace the archer's. */
    CHECK(scoutType->build.cost[0] == 10 && scoutType->build.cost[1] == 5);
    int32_t camp = definitionsFindEntityType(&definitions, "camp");
    int32_t hut = definitionsFindEntityType(&definitions, "hut");
    CHECK(camp >= 0 && hut >= 0);
    CHECK(scoutType->build.producers == (EntityTypeSet)1 << camp);
    CHECK(archerType->build.producers == (EntityTypeSet)1 << hut);

    static const struct {
        const char* game;
        const char* reason;
    } refusals[] = {
        {"/inheritanceCycle", "lead back"},
        {"/inheritanceMissing", "does not exist"},
        {"/inheritanceAcross", "one of the buildings"},
    };
    for (size_t index = 0; index < sizeof refusals / sizeof refusals[0]; index++) {
        char folder[512];
        snprintf(folder, sizeof folder, "%s%s", PHANTOM_FIXTURE_FOLDER, refusals[index].game);
        CHECK(!definitionsLoad(folder, &definitions, error, sizeof error));
        if (strstr(error, refusals[index].reason) == NULL) {
            fprintf(stderr, "expected \"%s\", got \"%s\"\n", refusals[index].reason, error);
        }
        CHECK(strstr(error, refusals[index].reason) != NULL);
    }
}

/*
 * A flying class reads its altitude in cells and has no costs, weapons
 * read what they hit, the ground alone unless they list their targets, and
 * a resource reads the units per second by which its fields regrow.
 */
static void testFlight(void) {
    static GameDefinitions definitions;
    char error[256];
    bool loaded =
        definitionsLoad(PHANTOM_FIXTURE_FOLDER "/flight", &definitions, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    CHECK(!definitions.movementClasses[0].flying && definitions.movementClasses[1].flying);
    CHECK(definitions.movementClasses[1].altitude == 3 * FIXED_ONE);
    CHECK(definitions.movementClasses[0].climb == FIXED_ONE);
    const EntityDefinition* gunship = findType(&definitions, "gunship");
    const EntityDefinition* flak = findType(&definitions, "flak");
    const EntityDefinition* rifleman = findType(&definitions, "rifleman");
    CHECK(gunship->movement.movementClass == 1);
    CHECK(!gunship->weapon.hitsAir && !gunship->weapon.ignoresGround);
    CHECK(flak->weapon.hitsAir && flak->weapon.ignoresGround);
    CHECK(rifleman->weapon.hitsAir && !rifleman->weapon.ignoresGround);
    CHECK(definitions.resources[0].regrowth == FIXED_ONE / 2);

    /* The altitude and the targets join the hash. */
    static GameDefinitions changed;
    changed = definitions;
    changed.movementClasses[1].altitude += FIXED_ONE;
    CHECK(definitionsHash(&changed) != definitionsHash(&definitions));
    changed = definitions;
    changed.entityTypes[1].weapon.hitsAir = false;
    CHECK(definitionsHash(&changed) != definitionsHash(&definitions));
    changed = definitions;
    changed.movementClasses[0].climb = 0;
    CHECK(definitionsHash(&changed) != definitionsHash(&definitions));
    changed = definitions;
    changed.resources[0].regrowth = 0;
    CHECK(definitionsHash(&changed) != definitionsHash(&definitions));

    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/flightWithCosts", &definitions, error,
                           sizeof error));
    CHECK(strstr(error, "has no costs") != NULL);
}

static void testBrokenGameIsRejected(void) {
    GameDefinitions definitions;
    char error[256];
    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/broken", &definitions, error, sizeof error));
    CHECK(strstr(error, "drifter") != NULL && strstr(error, "hover") != NULL);
    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/absent", &definitions, error, sizeof error));
    CHECK(strstr(error, "cannot be read") != NULL);
    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/unproducible", &definitions, error,
                           sizeof error));
    CHECK(strstr(error, "worker") != NULL && strstr(error, "producedBy") != NULL);
    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/escapingFont", &definitions, error,
                           sizeof error));
    CHECK(strstr(error, "fonts.text") != NULL && strstr(error, "inside the game folder") != NULL);
    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/escapingFallback", &definitions, error,
                           sizeof error));
    CHECK(strstr(error, "fallbacks[2]") != NULL && strstr(error, "inside the game folder") != NULL);
}

int main(void) {
    testGameSettings();
    testTerrainAndMovementClasses();
    testUnitConversion();
    testEconomy();
    testHashIsStable();
    testInheritance();
    testFlight();
    testBrokenGameIsRejected();
    return EXIT_SUCCESS;
}
