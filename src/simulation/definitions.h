#pragma once

#include "core/angle.h"
#include "core/fixedPoint.h"

#include <stdint.h>

/*
 * The game definitions as the engine uses them during play. They are
 * written in Lua, and the loader in src/data converts every number to
 * fixed point and every duration and speed from seconds to ticks while it
 * fills these structures. The simulation never calls Lua for a definition.
 */

enum {
    DEFINITIONS_NAME_CAPACITY = 32,
    DEFINITIONS_MAX_TERRAIN_CLASSES = 16,
    DEFINITIONS_MAX_MOVEMENT_CLASSES = 8,
    DEFINITIONS_MAX_ENTITY_TYPES = 64,
    /* The largest footprint edge of a building, in cells. */
    DEFINITIONS_MAX_FOOTPRINT = 8,
};

/* The components that an entity type can list. Each one is a bit. */
typedef enum ComponentFlag {
    COMPONENT_MOVEMENT = 1 << 0,
    COMPONENT_WEAPON = 1 << 1,
    COMPONENT_HEALTH = 1 << 2,
    COMPONENT_SIGHT = 1 << 3,
    COMPONENT_BUILDING = 1 << 4,
} ComponentFlag;

/*
 * A terrain class such as ground or rock. The colour is only read by the
 * renderer, which draws each class as a plain coloured cell for now.
 */
typedef struct TerrainClass {
    char name[DEFINITIONS_NAME_CAPACITY];
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} TerrainClass;

/*
 * A movement class such as foot or wheeled. The cost of a terrain class
 * multiplies the time needed to cross one of its cells, and a cost of zero
 * means that the class cannot enter it at all.
 */
typedef struct MovementClass {
    char name[DEFINITIONS_NAME_CAPACITY];
    Fixed costs[DEFINITIONS_MAX_TERRAIN_CLASSES];
} MovementClass;

/* How an entity moves. Speeds and turn rates are already per tick. */
typedef struct MovementDefinition {
    uint8_t movementClass;
    /* World units covered in one tick on terrain with a cost of one. */
    Fixed speed;
    /* The largest change of facing in one tick. */
    Angle turnRate;
} MovementDefinition;

/* A weapon that hits its target at once. */
typedef struct WeaponDefinition {
    Fixed range;
    Fixed damage;
    uint32_t cooldownTicks;
} WeaponDefinition;

typedef struct HealthDefinition {
    Fixed maximum;
} HealthDefinition;

/* How far an entity sees. The sight system arrives in a later milestone. */
typedef struct SightDefinition {
    Fixed range;
} SightDefinition;

/* A building occupies a rectangle of cells that nothing can move through. */
typedef struct BuildingDefinition {
    uint8_t width;
    uint8_t height;
} BuildingDefinition;

/*
 * The definition of one kind of entity, such as a unit or a building. Only
 * the parts whose component bit is set in components are meaningful.
 */
typedef struct EntityDefinition {
    char name[DEFINITIONS_NAME_CAPACITY];
    uint32_t components;
    /* The radius of the entity's round outline, in world units. */
    Fixed radius;
    MovementDefinition movement;
    WeaponDefinition weapon;
    HealthDefinition health;
    SightDefinition sight;
    BuildingDefinition building;
} EntityDefinition;

/* The camera views of spritesAndViews.md. Only the front view exists so far. */
typedef enum ViewProjection {
    VIEW_FRONT,
} ViewProjection;

/* How a game is seen. The renderer alone reads these settings. */
typedef struct ViewDefinition {
    ViewProjection projection;
    /* The angle at which the camera looks down, in whole degrees. */
    uint32_t pitchDegrees;
    /* The width of one cell on the screen at a pixel scale of one. */
    uint32_t pixelsPerCell;
} ViewDefinition;

/* All definitions of one game. */
typedef struct GameDefinitions {
    char title[DEFINITIONS_NAME_CAPACITY * 2];
    uint32_t ticksPerSecond;
    ViewDefinition view;
    uint32_t terrainClassCount;
    TerrainClass terrainClasses[DEFINITIONS_MAX_TERRAIN_CLASSES];
    uint32_t movementClassCount;
    MovementClass movementClasses[DEFINITIONS_MAX_MOVEMENT_CLASSES];
    uint32_t entityTypeCount;
    EntityDefinition entityTypes[DEFINITIONS_MAX_ENTITY_TYPES];
} GameDefinitions;
