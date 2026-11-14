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
    /* A building's footprint is at most this many cells along each edge. */
    DEFINITIONS_MAX_FOOTPRINT = 8,
};

/* An entity type can list these components, and each one is a bit. */
typedef enum ComponentFlag {
    COMPONENT_MOVEMENT = 1 << 0,
    COMPONENT_WEAPON = 1 << 1,
    COMPONENT_HEALTH = 1 << 2,
    COMPONENT_SIGHT = 1 << 3,
    COMPONENT_BUILDING = 1 << 4,
    COMPONENT_TURRET = 1 << 5,
} ComponentFlag;

/*
 * A terrain class such as ground or rock. How a class looks is not part of
 * the definitions: the materials of a terrain set stand for the classes.
 */
typedef struct TerrainClass {
    char name[DEFINITIONS_NAME_CAPACITY];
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

/* The movement component says how an entity moves. Its rates are already per tick. */
typedef struct MovementDefinition {
    uint8_t movementClass;
    /* This many world units are covered in one tick on terrain with a cost of one. */
    Fixed speed;
    /* This is the largest change of facing in one tick. */
    Angle turnRate;
} MovementDefinition;

/* A weapon definition describes a weapon that hits its target at once. */
typedef struct WeaponDefinition {
    Fixed range;
    Fixed damage;
    uint32_t cooldownTicks;
} WeaponDefinition;

typedef struct HealthDefinition {
    Fixed maximum;
} HealthDefinition;

/* The sight component says how far an entity sees. The sight system comes later. */
typedef struct SightDefinition {
    Fixed range;
} SightDefinition;

/*
 * A turret aims the weapon on its own, so the hull keeps its facing while
 * the turret turns toward the target. Its rate is already per tick.
 */
typedef struct TurretDefinition {
    Angle turnRate;
} TurretDefinition;

/* A building occupies a rectangle of cells that nothing can move through. */
typedef struct BuildingDefinition {
    uint8_t width;
    uint8_t height;
} BuildingDefinition;

/*
 * The simple shape that the renderer draws for an entity whose definition
 * names no sprite, or whose sprite is missing. Only the renderer reads it.
 */
typedef enum PlaceholderShape {
    /* Vehicles are drawn as a long body with a wedge at the front. */
    PLACEHOLDER_BODY,
    /* Infantry is drawn as a disc with a mark that points the way it faces. */
    PLACEHOLDER_DISC,
    /* Buildings are drawn as a square over their footprint. */
    PLACEHOLDER_BLOCK,
} PlaceholderShape;

/*
 * The definition of one kind of entity, such as a unit or a building. Only
 * the parts whose component bit is set in components are meaningful.
 */
typedef struct EntityDefinition {
    char name[DEFINITIONS_NAME_CAPACITY];
    uint32_t components;
    /* The radius of the entity's round outline is measured in world units. */
    Fixed radius;
    /*
     * The sprite names the render recipe in the game's models folder and the
     * frames packed from it, or is empty. Only the renderer reads it.
     */
    char sprite[DEFINITIONS_NAME_CAPACITY];
    PlaceholderShape placeholder;
    MovementDefinition movement;
    WeaponDefinition weapon;
    HealthDefinition health;
    SightDefinition sight;
    BuildingDefinition building;
    TurretDefinition turret;
} EntityDefinition;

/*
 * These are the camera views of spritesAndViews.md. The front view faces
 * north, so the grid appears as squares, and the isometric view is turned
 * by 45 degrees, so the grid appears as diamonds.
 */
typedef enum ViewProjection {
    VIEW_FRONT,
    VIEW_ISOMETRIC,
} ViewProjection;

/* The view settings say how a game is seen, and only the renderer reads them. */
typedef struct ViewDefinition {
    ViewProjection projection;
    /* The pitch is the angle at which the camera looks down, in whole degrees. */
    uint32_t pitchDegrees;
    /* This is the width of one cell on the screen at a pixel scale of one. */
    uint32_t pixelsPerCell;
} ViewDefinition;

/* The game definitions hold all definitions of one game. */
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
