/*
 * Loads the definitions of the proving ground and checks that every value
 * arrives in the C structures with the right conversion: numbers to fixed
 * point, speeds and turn rates to amounts per tick, and cooldowns to
 * ticks. A broken game must be rejected with a message that names the
 * cause.
 */

#include "check.h"
#include "data/definitionsLoader.h"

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
    CHECK(definitions.ticksPerSecond == 30);
    CHECK(definitions.view.projection == VIEW_FRONT);
    CHECK(definitions.view.pitchDegrees == 45 && definitions.view.pixelsPerCell == 32);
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
    CHECK(definitions.entityTypeCount == 4);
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

static void testHashIsStable(void) {
    GameDefinitions first;
    GameDefinitions second;
    loadProvingGround(&first);
    loadProvingGround(&second);
    CHECK(definitionsHash(&first) == definitionsHash(&second));
    second.entityTypes[0].weapon.damage++;
    CHECK(definitionsHash(&first) != definitionsHash(&second));
}

static void testBrokenGameIsRejected(void) {
    GameDefinitions definitions;
    char error[256];
    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/broken", &definitions, error, sizeof error));
    CHECK(strstr(error, "drifter") != NULL && strstr(error, "hover") != NULL);
    CHECK(!definitionsLoad(PHANTOM_FIXTURE_FOLDER "/absent", &definitions, error, sizeof error));
    CHECK(strstr(error, "cannot be read") != NULL);
}

int main(void) {
    testGameSettings();
    testTerrainAndMovementClasses();
    testUnitConversion();
    testHashIsStable();
    testBrokenGameIsRejected();
    return EXIT_SUCCESS;
}
