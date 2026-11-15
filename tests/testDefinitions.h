#pragma once

#include "strategy/simulation/definitions.h"

#include <string.h>

/*
 * Definitions written directly in C for the simulation tests, so that the
 * tests can rely on exact numbers. There is one terrain class, ground, and
 * one movement class, foot.
 */
enum {
    TEST_TICKS_PER_SECOND = 30,
    /* The shooter moves and fires, with 25 health, 10 damage, range 3 and a 5-tick cooldown. */
    TEST_SHOOTER = 0,
    /* The tower is a building of one cell with the same weapon. */
    TEST_TOWER = 1,
    /* The dummy moves and can be hit, but it has no weapon. */
    TEST_DUMMY = 2,
    /* The tank is a shooter whose turret turns a tenth of a quarter turn per tick. */
    TEST_TANK = 3,
};

static inline GameDefinitions testDefinitions(void) {
    GameDefinitions definitions = {.ticksPerSecond = TEST_TICKS_PER_SECOND};
    definitions.terrainClassCount = 1;
    strcpy(definitions.terrainClasses[0].name, "ground");
    definitions.movementClassCount = 1;
    strcpy(definitions.movementClasses[0].name, "foot");
    definitions.movementClasses[0].costs[0] = FIXED_ONE;

    WeaponDefinition weapon = {
        .range = 3 * FIXED_ONE, .damage = 10 * FIXED_ONE, .cooldownTicks = 5};
    MovementDefinition movement = {.speed = FIXED_ONE / 10, .turnRate = ANGLE_QUARTER_TURN};
    definitions.entityTypeCount = 4;
    definitions.entityTypes[TEST_SHOOTER] = (EntityDefinition){
        .name = "shooter",
        .components = COMPONENT_MOVEMENT | COMPONENT_WEAPON | COMPONENT_HEALTH,
        .radius = FIXED_ONE / 4,
        .movement = movement,
        .weapon = weapon,
        .health = {25 * FIXED_ONE},
    };
    definitions.entityTypes[TEST_TOWER] = (EntityDefinition){
        .name = "tower",
        .components = COMPONENT_WEAPON | COMPONENT_HEALTH | COMPONENT_BUILDING,
        .radius = FIXED_ONE / 2,
        .weapon = weapon,
        .health = {100 * FIXED_ONE},
        .building = {.width = 1, .height = 1},
    };
    definitions.entityTypes[TEST_DUMMY] = (EntityDefinition){
        .name = "dummy",
        .components = COMPONENT_MOVEMENT | COMPONENT_HEALTH,
        .radius = FIXED_ONE / 4,
        .movement = movement,
        .health = {40 * FIXED_ONE},
    };
    definitions.entityTypes[TEST_TANK] = definitions.entityTypes[TEST_SHOOTER];
    strcpy(definitions.entityTypes[TEST_TANK].name, "tank");
    definitions.entityTypes[TEST_TANK].components |= COMPONENT_TURRET;
    definitions.entityTypes[TEST_TANK].turret.turnRate = ANGLE_QUARTER_TURN / 10;
    return definitions;
}

/* Returns the position at the south-western corner of the cell (x, y). */
static inline WorldPosition testPosition(int32_t x, int32_t y) {
    return (WorldPosition){fixedFromInt(x), fixedFromInt(y), 0};
}
