#pragma once

#include "strategy/simulation/position.h"
#include "testDefinitions.h"

/*
 * Definitions of an economy written directly in C for the tests of
 * harvesting, production and buildings. They build on testDefinitions, so
 * the shooter, the tower, the dummy and the tank keep their numbers, and
 * the types below follow them. Ground is buildable, and a second terrain
 * class, rock, is neither buildable nor passable. There is one resource,
 * ore, of which every player starts with 1000 units.
 */
enum {
    TEST_STARTING_ORE = 1000,
    /* The harvester carries 100 ore, gathers 10 per tick and unloads 50 per tick. */
    TEST_HARVESTER = 4,
    /* The refinery has a footprint of two by two, uses 10 power and brings a harvester. */
    TEST_REFINERY = 5,
    /* The yard has a footprint of three by three and produces buildings in a queue of three. */
    TEST_YARD = 6,
    /* The plant has a footprint of two by two and makes 20 power. */
    TEST_PLANT = 7,
    /* The barracks need a plant, use 30 power and produce dummies in a queue of two. */
    TEST_BARRACKS = 8,
    TEST_ROCK = 1,
};

/* Returns a building definition with a footprint, health and a cost in ore over some ticks. */
static inline EntityDefinition testBuilding(const char* name, uint8_t edge, int32_t power,
                                            uint32_t cost, uint32_t ticks) {
    EntityDefinition type = {
        .components = COMPONENT_HEALTH | COMPONENT_BUILDING,
        .radius = FIXED_ONE,
        .health = {100 * FIXED_ONE},
        .building = {.width = edge, .height = edge, .power = power},
        .buildable = true,
        .build = {.cost = {cost}, .ticks = ticks},
    };
    strcpy(type.name, name);
    return type;
}

static inline GameDefinitions testEconomyDefinitions(void) {
    GameDefinitions definitions = testDefinitions();
    definitions.terrainClasses[0].buildable = true;
    definitions.terrainClassCount = 2;
    strcpy(definitions.terrainClasses[TEST_ROCK].name, "rock");
    definitions.resourceCount = 1;
    strcpy(definitions.resources[0].name, "ore");
    definitions.resources[0].startingStock = TEST_STARTING_ORE;
    definitions.rules = (GameRules){
        .placementDistance = 2,
        .sellShare = FIXED_ONE / 2,
        .repairPerTick = FIXED_ONE / 8,
        .repairShare = FIXED_ONE / 2,
        .shortageSpeed = FIXED_ONE / 2,
    };
    EntityTypeSet yard = (EntityTypeSet)1 << TEST_YARD;
    EntityTypeSet barracks = (EntityTypeSet)1 << TEST_BARRACKS;
    EntityTypeSet plant = (EntityTypeSet)1 << TEST_PLANT;

    EntityDefinition* harvester = &definitions.entityTypes[TEST_HARVESTER];
    *harvester = definitions.entityTypes[TEST_DUMMY];
    strcpy(harvester->name, "harvester");
    harvester->components |= COMPONENT_HARVESTER;
    harvester->movement.speed = FIXED_ONE / 4;
    harvester->harvester = (HarvesterDefinition){
        .capacity = 100, .gatherPerTick = 10 * FIXED_ONE, .unloadPerTick = 50 * FIXED_ONE};

    definitions.entityTypes[TEST_REFINERY] = testBuilding("refinery", 2, -10, 200, 10);
    definitions.entityTypes[TEST_REFINERY].components |= COMPONENT_REFINERY;
    definitions.entityTypes[TEST_REFINERY].refinery.accepts = 1;
    definitions.entityTypes[TEST_REFINERY].building.hasFreeUnit = true;
    definitions.entityTypes[TEST_REFINERY].building.freeUnit = TEST_HARVESTER;
    definitions.entityTypes[TEST_REFINERY].build.producers = yard;
    definitions.entityTypes[TEST_REFINERY].build.prerequisites = plant;

    definitions.entityTypes[TEST_YARD] = testBuilding("yard", 3, 0, 1000, 30);
    definitions.entityTypes[TEST_YARD].components |= COMPONENT_FACTORY;
    definitions.entityTypes[TEST_YARD].factory.queueLength = 3;

    definitions.entityTypes[TEST_PLANT] = testBuilding("plant", 2, 20, 100, 10);
    definitions.entityTypes[TEST_PLANT].build.producers = yard;

    definitions.entityTypes[TEST_BARRACKS] = testBuilding("barracks", 2, -30, 300, 10);
    definitions.entityTypes[TEST_BARRACKS].components |= COMPONENT_FACTORY;
    definitions.entityTypes[TEST_BARRACKS].factory.queueLength = 2;
    definitions.entityTypes[TEST_BARRACKS].build.producers = yard;
    definitions.entityTypes[TEST_BARRACKS].build.prerequisites = plant;

    EntityDefinition* dummy = &definitions.entityTypes[TEST_DUMMY];
    dummy->buildable = true;
    dummy->build = (BuildDefinition){.cost = {100}, .ticks = 10, .producers = barracks};
    definitions.entityTypeCount = TEST_BARRACKS + 1;
    return definitions;
}

/* Returns the position in the middle of the cell (x, y). */
static inline WorldPosition testCellCentre(int32_t x, int32_t y) {
    return (WorldPosition){fixedFromInt(x) + FIXED_ONE / 2, fixedFromInt(y) + FIXED_ONE / 2, 0};
}
