#pragma once

#include "core/angle.h"
#include "core/fixedPoint.h"

#include <stdbool.h>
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
    /* A game has at most this many resource types, and players keep a stock of each. */
    DEFINITIONS_MAX_RESOURCES = 4,
    /* A factory's queue holds at most this many orders. */
    DEFINITIONS_MAX_QUEUE = 8,
};

/*
 * A set of entity types, one bit per type, which is how prerequisites and
 * producers are kept. It needs one bit for every possible entity type.
 */
typedef uint64_t EntityTypeSet;

_Static_assert(DEFINITIONS_MAX_ENTITY_TYPES <= 64, "an entity type set holds one bit per type");

/* An entity type can list these components, and each one is a bit. */
typedef enum ComponentFlag {
    COMPONENT_MOVEMENT = 1 << 0,
    COMPONENT_WEAPON = 1 << 1,
    COMPONENT_HEALTH = 1 << 2,
    COMPONENT_SIGHT = 1 << 3,
    COMPONENT_BUILDING = 1 << 4,
    COMPONENT_TURRET = 1 << 5,
    /* A harvester gathers a resource from the map and brings it to a refinery. */
    COMPONENT_HARVESTER = 1 << 6,
    /* A refinery takes the resources that harvesters unload and credits its owner. */
    COMPONENT_REFINERY = 1 << 7,
    /* A factory produces the entity types that name it as their producer, one at a time. */
    COMPONENT_FACTORY = 1 << 8,
} ComponentFlag;

/*
 * A terrain class such as ground or rock. How a class looks is not part of
 * the definitions: the materials of a terrain set stand for the classes.
 */
typedef struct TerrainClass {
    char name[DEFINITIONS_NAME_CAPACITY];
    /* Buildings may only be placed on cells whose terrain class is buildable. */
    bool buildable;
} TerrainClass;

/*
 * A resource type such as ore. Fields of it lie in the cells of a map, and
 * every player keeps a stock of it, which starts at the given amount.
 * Amounts are whole units. The label names the resource on the sidebar,
 * and only the interface reads it; the colour only serves the renderer.
 */
typedef struct ResourceType {
    char name[DEFINITIONS_NAME_CAPACITY];
    char label[DEFINITIONS_NAME_CAPACITY];
    uint32_t startingStock;
    uint8_t red;
    uint8_t green;
    uint8_t blue;
} ResourceType;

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
/* How a projectile flies: straight at its aim, or along an arc over everything between. */
typedef enum ProjectileArc {
    PROJECTILE_STRAIGHT,
    PROJECTILE_BALLISTIC,
} ProjectileArc;

/*
 * A weapon's projectile, as decision 47 settled. A weapon without one hits
 * at once. A projectile flies at its speed to the place its target stood
 * when it was fired, or follows the target when it homes, and does its
 * damage where it lands: to the target alone when that is still there, or
 * to everything within the splash radius, less with the distance from the
 * middle, its owner's entities too only when friendly fire is on.
 */
typedef struct ProjectileDefinition {
    bool used;
    uint8_t arc;
    bool homing;
    bool friendlyFire;
    /* Cells per tick. */
    Fixed speed;
    /* Zero hits the target alone. */
    Fixed splashRadius;
} ProjectileDefinition;

typedef struct WeaponDefinition {
    Fixed range;
    Fixed damage;
    uint32_t cooldownTicks;
    ProjectileDefinition projectile;
} WeaponDefinition;

typedef struct HealthDefinition {
    Fixed maximum;
} HealthDefinition;

/* The sight component says how far an entity sees, which the sight system uses for its owner. */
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

/*
 * A building occupies a rectangle of cells that nothing can move through.
 * Its power is what it adds to its owner's supply, so a building that
 * uses power has a negative value. A building that needs power stops
 * operating while its owner's buildings use more power than they make; a
 * defence then stops firing. The free unit, when the definition names one,
 * appears beside the building once it has been placed.
 */
typedef struct BuildingDefinition {
    uint8_t width;
    uint8_t height;
    int32_t power;
    bool needsPower;
    bool hasFreeUnit;
    uint16_t freeUnit;
} BuildingDefinition;

/*
 * A harvester gathers one resource type from the cells of the map. Its
 * rates are already per tick, in fixed point, because a harvester often
 * moves less than one unit in one tick.
 */
typedef struct HarvesterDefinition {
    uint8_t resource;
    uint32_t capacity;
    Fixed gatherPerTick;
    Fixed unloadPerTick;
} HarvesterDefinition;

/* A refinery takes the resource types whose bits are set. */
typedef struct RefineryDefinition {
    uint32_t accepts;
} RefineryDefinition;

/* A factory works through a queue of at most this many orders. */
typedef struct FactoryDefinition {
    uint32_t queueLength;
} FactoryDefinition;

/*
 * The build definition says how an entity type is produced: what it costs
 * of each resource, how many ticks it takes at full speed, which entity
 * types can produce it and which buildings its owner must have first.
 */
typedef struct BuildDefinition {
    uint32_t cost[DEFINITIONS_MAX_RESOURCES];
    uint32_t ticks;
    EntityTypeSet producers;
    EntityTypeSet prerequisites;
} BuildDefinition;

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
    /* The label names the type on the sidebar's buttons. Only the interface reads it. */
    char label[DEFINITIONS_NAME_CAPACITY];
    PlaceholderShape placeholder;
    /* Only a type that can be built has a build definition. */
    bool buildable;
    BuildDefinition build;
    MovementDefinition movement;
    WeaponDefinition weapon;
    HealthDefinition health;
    SightDefinition sight;
    BuildingDefinition building;
    TurretDefinition turret;
    HarvesterDefinition harvester;
    RefineryDefinition refinery;
    FactoryDefinition factory;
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

/*
 * The roles in which the interface writes text. Each role uses a font that
 * the game chooses, so the look of the text belongs to the game's data.
 */
typedef enum FontRole {
    /* Labels, buttons, tooltips, messages and the text of missions. */
    FONT_ROLE_TEXT,
    /* Headings and numbers, such as the stock, the power and titles. */
    FONT_ROLE_HEADING,
    FONT_ROLE_COUNT,
} FontRole;

enum {
    /* A font file is named by a path of at most this many bytes inside the game folder. */
    DEFINITIONS_PATH_CAPACITY = 128,
};

/*
 * The font of one role: a TrueType file inside the game folder, its size in
 * window pixels per em, and the smallest size to which the interface may
 * shrink a text so that it fits. A role whose file is empty has no font of
 * its own. Only the renderer and the interface read the fonts.
 */
typedef struct FontDefinition {
    char file[DEFINITIONS_PATH_CAPACITY];
    uint32_t size;
    uint32_t smallest;
} FontDefinition;

/*
 * The rules of the economy that a game writes in Lua. A new building must
 * lie within the placement distance, in cells, of a building that its
 * owner already has. Selling returns the sell share of the cost. Repairing
 * restores the repair speed's share of the maximum health per tick, and a
 * full repair costs the repair share of the building's cost. While the
 * buildings of a player use more power than they make, production runs at
 * the shortage speed's share of its full speed.
 */
typedef struct GameRules {
    uint32_t placementDistance;
    Fixed sellShare;
    Fixed repairPerTick;
    Fixed repairShare;
    Fixed shortageSpeed;
} GameRules;

/* The game definitions hold all definitions of one game. */
typedef struct GameDefinitions {
    char title[DEFINITIONS_NAME_CAPACITY * 2];
    /* Each player sees only what its entities see, unless the game or the match turns it off. */
    bool fogOfWar;
    uint32_t ticksPerSecond;
    ViewDefinition view;
    FontDefinition fonts[FONT_ROLE_COUNT];
    uint32_t terrainClassCount;
    TerrainClass terrainClasses[DEFINITIONS_MAX_TERRAIN_CLASSES];
    uint32_t movementClassCount;
    MovementClass movementClasses[DEFINITIONS_MAX_MOVEMENT_CLASSES];
    uint32_t resourceCount;
    ResourceType resources[DEFINITIONS_MAX_RESOURCES];
    GameRules rules;
    uint32_t entityTypeCount;
    EntityDefinition entityTypes[DEFINITIONS_MAX_ENTITY_TYPES];
} GameDefinitions;
