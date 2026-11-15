#pragma once

#include "engine/core/angle.h"
#include "engine/core/arena.h"
#include "engine/core/byteStream.h"
#include "engine/core/fixedPoint.h"
#include "engine/core/handle.h"
#include "engine/core/pool.h"
#include "engine/core/random.h"
#include "strategy/simulation/clusterMap.h"
#include "strategy/simulation/commands.h"
#include "strategy/simulation/definitions.h"
#include "strategy/simulation/flowField.h"
#include "strategy/simulation/grid.h"
#include "strategy/simulation/position.h"
#include "strategy/simulation/routeFinding.h"
#include "strategy/simulation/routePlanner.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * The deterministic game simulation, built as the small entity component
 * system of entityModel.md. An entity is a handle into a pool. The data
 * that every tick reads, which is position, facing, owner, entity type and
 * health, lives in packed arrays indexed by the handle's slot, and the
 * abilities of an entity are components chosen by its definition. The
 * systems run once per tick in the fixed order of a single table, and each
 * visits the entities in the order of their index.
 */

enum {
    WORLD_MAX_ENTITIES = 4096,
    WORLD_MAX_PLAYERS = 8,
    /* A map has at most this many cells along each edge; tenthMilestoneSimulation.md says why. */
    WORLD_MAX_EDGE = 512,
    /* One tick applies at most this many commands. */
    WORLD_MAX_COMMANDS_PER_TICK = 64,
    /* A route keeps this many waypoints, and a longer one is continued later. */
    WORLD_MAX_WAYPOINTS = 32,
    /* Every cell of the largest map may hold resources. */
    WORLD_MAX_RESOURCE_CELLS = WORLD_MAX_EDGE * WORLD_MAX_EDGE,
    /* The index of the resource fields groups them in squares of this many cells along an edge. */
    WORLD_FIELD_BUCKET_EDGE = 16,
    /* Production advances by this many steps per tick at full speed. */
    WORLD_PROGRESS_PER_TICK = 1024,
    /* A tick records at most this many events, and later ones are only counted. */
    WORLD_MAX_EVENTS = 4096,
    /* A unit that a mission creates appears at most this many rings of cells from its place. */
    WORLD_SPAWN_RINGS = 8,
    /* At most this many projectiles fly at once; a weapon that would fire one more holds it. */
    WORLD_MAX_PROJECTILES = 4096,
    /* The sight system brings every player's view up to date once in this many ticks. */
    WORLD_SIGHT_INTERVAL = 5,
    /* The version of the simulation section that worldSave writes. */
    WORLD_STATE_VERSION = 7,
};

/* These are the states of a moving entity. */
typedef enum MovementState {
    MOVEMENT_IDLE,
    /*
     * The entity has a goal and waits for its route. Meanwhile it may walk
     * a leg toward the goal, whose waypoints it then holds (see Movement).
     */
    MOVEMENT_WAITING,
    MOVEMENT_FOLLOWING,
    /* The entity follows its group's flow field, or waits until the field is ready. */
    MOVEMENT_FLOWING,
} MovementState;

/* This is the movement component of an entity. */
typedef struct Movement {
    WorldPosition goal;
    /* The current route ends here, which is the goal whenever the goal can be reached. */
    WorldPosition routeEnd;
    uint32_t waypoints[WORLD_MAX_WAYPOINTS];
    uint8_t waypointCount;
    uint8_t nextWaypoint;
    uint8_t state;
    /* This tells whether the waypoints reach the end of the route. */
    bool routeComplete;
    /* This is true while a route request for the entity is queued or searched. */
    bool routeRequested;
    /* This is the slot of the flow field the entity follows, plus one, or zero for none. */
    uint8_t flowField;
    /* This counts the ticks without progress toward the goal, which reveals a blocked path. */
    uint16_t stalledTicks;
    Fixed closestDistance;
    /*
     * A waiting entity walks legs toward its goal until its route is
     * planned: its waypoints then hold the leg, and the route end is where
     * the leg ends. It takes no further leg once a leg would bring it no
     * nearer, or once it stalled on one, until it asks for a route again.
     */
    bool waitsInPlace;
} Movement;

/*
 * The standing order of a unit beyond its route. On an attack move the
 * unit heads for the goal, fights every enemy that comes within its
 * weapon's range on the way, and heads on once the enemy is gone. A unit
 * that moves in formation goes no faster than the group's slowest member,
 * so the group arrives in its shape.
 */
typedef struct UnitOrder {
    bool attackMove;
    WorldPosition attackGoal;
    /* The largest step of the unit per tick, or zero for its own speed. */
    Fixed speedLimit;
} UnitOrder;

/* This is the weapon component of an entity. */
typedef struct Weapon {
    Handle target;
    /* This is true when a command ordered the target, and the entity then follows it. */
    bool ordered;
    uint32_t cooldown;
    /* Renderers show the tick of the last shot and the point that it hit. */
    uint32_t lastShotTick;
    WorldPosition shotAt;
} Weapon;

/*
 * These are the states of a harvester. A harvester that its player moves
 * becomes idle and stays so until it is told to harvest again.
 */
typedef enum HarvesterState {
    HARVESTER_IDLE,
    /* The harvester looks for a field, or for a refinery once it is full, and waits when none. */
    HARVESTER_SEEKING,
    HARVESTER_TO_FIELD,
    HARVESTER_GATHERING,
    HARVESTER_TO_REFINERY,
    HARVESTER_UNLOADING,
} HarvesterState;

/* This is the harvester component of an entity. */
typedef struct Harvester {
    uint8_t state;
    uint16_t cargo;
    /* This collects the fractions of a unit gathered or unloaded per tick. */
    Fixed progress;
    /* This is the field that the harvester heads for or gathers from, or -1 for none. */
    int32_t field;
    /* The next field is the one nearest to this point. */
    WorldPosition searchPoint;
    Handle refinery;
    /* A harvester that found nothing to do waits this many ticks before it looks again. */
    uint16_t waitTicks;
} Harvester;

/*
 * This is the factory component of an entity. The order at the head of the
 * queue is the one in production, and it has paid its share of the cost
 * for the progress made so far. A finished unit leaves as soon as a cell
 * beside the factory is free, and a finished building waits to be placed.
 * At most one factory of each entity type is primary for its owner.
 */
typedef struct Factory {
    uint16_t queue[DEFINITIONS_MAX_QUEUE];
    uint8_t queueCount;
    /* The progress counts WORLD_PROGRESS_PER_TICK steps for every tick at full speed. */
    uint32_t progress;
    uint32_t paid[DEFINITIONS_MAX_RESOURCES];
    bool ready;
    bool hasRally;
    WorldPosition rally;
    bool primary;
} Factory;

/*
 * A building under repair counts the health that it has regained and what
 * it has paid for that, so every step pays its exact share of the cost.
 */
typedef struct Repair {
    bool active;
    Fixed healed;
    uint32_t paid[DEFINITIONS_MAX_RESOURCES];
} Repair;

/*
 * The economy of one player: the stock of every resource, the power that
 * its buildings make and use, and the set of building types that it has,
 * which the prerequisites of the tech tree are checked against.
 */
typedef struct PlayerEconomy {
    uint32_t stock[DEFINITIONS_MAX_RESOURCES];
    int32_t powerMade;
    int32_t powerUsed;
    EntityTypeSet buildings;
} PlayerEconomy;

/*
 * The cells that hold resources, in the order of their cell numbers, with
 * the type and the remaining amount of each. A harvester names a field by
 * its position in this list. The capacity of a field is the amount that
 * the map gave it, up to which a resource that regrows fills it again; it
 * follows from the map, so a saved game does not hold it.
 *
 * The index finds the fields near a point without walking the whole list:
 * the map is cut into squares of WORLD_FIELD_BUCKET_EDGE cells, and the
 * fields of each square lie together in bucketFields, in the order of the
 * list, from bucketStarts[square] up to bucketStarts[square + 1]. The
 * fields never move, so the index follows from their cells; it is built
 * when the fields are set or restored and never saved. The claim marks
 * are the harvest system's scratch bits, one per field, clear between
 * searches.
 */
typedef struct ResourceFields {
    uint32_t count;
    /* The list has room for this many fields, one for every cell of the map. */
    uint32_t room;
    uint32_t* cells;
    uint8_t* types;
    uint16_t* amounts;
    uint16_t* capacities;
    uint32_t bucketColumns;
    uint32_t bucketRows;
    uint32_t* bucketStarts;
    uint32_t* bucketFields;
    uint8_t* claimMarks;
} ResourceFields;

/*
 * The pool keeps this record for each entity: its components, whether it
 * dies, and whether its death is a sale, which only the events report.
 */
typedef struct EntityRecord {
    uint32_t components;
    bool dying;
    bool sold;
} EntityRecord;

/*
 * The kinds of things that happen in a tick, which missions react to and
 * the audio turns into sounds. They are only reported; nothing in the
 * simulation reads them.
 */
typedef enum WorldEventKind {
    /* An entity was removed from the world, because it died or was sold. */
    WORLD_EVENT_REMOVED = 1,
    /* A building was placed on the map, which finishes it. */
    WORLD_EVENT_BUILDING_FINISHED = 2,
    /* An entity fired its weapon; the event describes the entity that fired. */
    WORLD_EVENT_SHOT = 3,
    /* A factory let a finished unit out; the event describes the new unit. */
    WORLD_EVENT_UNIT_PRODUCED = 4,
    /* A building finished in a factory and waits to be placed; the event describes the factory. */
    WORLD_EVENT_BUILDING_READY = 5,
    /*
     * A projectile landed; the event describes the entity type and owner of
     * the shooter, and the position is where the projectile landed.
     */
    WORLD_EVENT_IMPACT = 6,
} WorldEventKind;

/*
 * One event of a tick, with the entity as it was at that moment. The
 * handle of a removed entity is already stale when the event is read.
 */
typedef struct WorldEvent {
    uint8_t kind;
    bool sold;
    Handle entity;
    uint16_t entityType;
    uint8_t owner;
    WorldPosition position;
} WorldEvent;

/* The part of an entity that a renderer may see. */
typedef struct EntityView {
    Handle entity;
    WorldPosition position;
    Angle facing;
    /* The turret's facing, which equals the facing when the entity has no turret. */
    Angle turretFacing;
    uint8_t owner;
    uint16_t entityType;
    Fixed health;
    /* This is true while the entity travels along a route or a ready flow field. */
    bool moving;
    uint32_t lastShotTick;
    WorldPosition shotAt;
    /* A harvester shows how much it carries. */
    uint16_t cargo;
    bool repairing;
    /* A building that needs power shows that it has stopped for the lack of it. */
    bool unpowered;
} EntityView;

/* The part of a factory that a renderer or an interface may see. */
typedef struct FactoryView {
    Handle entity;
    uint8_t queueCount;
    uint16_t queue[DEFINITIONS_MAX_QUEUE];
    /* This is the share of the head of the queue that is done, from 0 to FIXED_ONE. */
    Fixed progress;
    bool ready;
    bool hasRally;
    WorldPosition rally;
    /* The primary factory of its kind takes the orders that the interface gives that kind. */
    bool primary;
} FactoryView;

/*
 * The read-only description of the world that the simulation publishes
 * after each tick. Renderers read only this description, never the world
 * itself, so data flows from the simulation to the renderer only. The
 * entities and the factories appear in the order of their index, and the
 * amounts of the resource fields in the order of their cells.
 */
/*
 * A projectile in flight. Its serial number is its own for the whole
 * flight, so a renderer can pair it across snapshots and blend its place.
 */
typedef struct ProjectileView {
    uint32_t serial;
    WorldPosition position;
    uint8_t owner;
    uint16_t shooterType;
} ProjectileView;

typedef struct WorldSnapshot {
    uint32_t tick;
    uint32_t entityCount;
    EntityView entities[WORLD_MAX_ENTITIES];
    uint32_t playerCount;
    PlayerEconomy players[WORLD_MAX_PLAYERS];
    uint32_t factoryCount;
    FactoryView factories[WORLD_MAX_ENTITIES];
    uint32_t resourceCount;
    uint16_t resourceAmounts[WORLD_MAX_RESOURCE_CELLS];
    /* The events of the tick, which the audio plays; the handles of removed entities are stale. */
    uint32_t eventCount;
    WorldEvent events[WORLD_MAX_EVENTS];
    /* The projectiles in flight, in the order of their serial numbers. */
    uint32_t projectileCount;
    ProjectileView projectiles[WORLD_MAX_PROJECTILES];
    /*
     * Whether each player has the minimap: always, unless the game has a
     * building that provides it, and then while the player owns one that
     * stands and operates.
     */
    bool minimapAvailable[WORLD_MAX_PLAYERS];
} WorldSnapshot;

/*
 * A projectile in flight, which the projectile system moves every tick.
 * It flies from where it was fired toward its aim, which follows the
 * target while a homing projectile's target lives; the distance it has
 * flown and the whole length of its way give the height of an arc.
 */
typedef struct Projectile {
    uint32_t serial;
    WorldPosition position;
    WorldPosition origin;
    WorldPosition aim;
    Handle target;
    uint16_t shooterType;
    uint8_t owner;
    Fixed travelled;
} Projectile;

/*
 * What a player knows of a cell, as bits: whether one of the player's
 * entities sees it now, whether the player has ever seen it, and whether a
 * mission has revealed it for good, which counts as seeing it.
 */
typedef enum Visibility {
    VISIBILITY_SEEN = 1,
    VISIBILITY_EXPLORED = 2,
    VISIBILITY_REVEALED = 4,
} Visibility;

/* The neighbour grid links the entities of each square of cells into a list. */
typedef struct NeighbourGrid {
    uint32_t width;
    uint32_t height;
    int32_t* first;
    int32_t* next;
} NeighbourGrid;

/*
 * The complete state of a simulation. All of its memory is taken from its
 * own arena when it is created, so a tick never allocates.
 */
typedef struct World {
    Arena arena;
    GameDefinitions definitions;
    Grid grid;
    /* The route finder serves every search inside a cluster, which finishes at once. */
    RouteFinder routeFinder;
    ClusterMap clusters;
    RoutePlanner planner;
    FlowFields flowFields;
    NeighbourGrid neighbours;
    Pool entities;
    WorldPosition* positions;
    Angle* facings;
    /* Turrets face the world in these angles, not relative to the hull. */
    Angle* turretFacings;
    uint8_t* owners;
    uint16_t* entityTypes;
    Fixed* healths;
    Movement* movements;
    UnitOrder* orders;
    Weapon* weapons;
    Harvester* harvesters;
    Factory* factories;
    Repair* repairs;
    /*
     * The states of the game's own components, one block of the layout's
     * stride per entity slot, or NULL when the game has none.
     */
    uint8_t* gameStates;
    Fixed* pendingDamage;
    WorldPosition* pushes;
    /* The route requests form a ring of entity handles. */
    Handle* routeRequests;
    uint32_t routeRequestFirst;
    uint32_t routeRequestCount;
    /* These name the entity whose route is being planned and the goal of that plan. */
    Handle routeSearchEntity;
    WorldPosition routeSearchGoal;
    uint32_t playerCount;
    PlayerEconomy players[WORLD_MAX_PLAYERS];
    ResourceFields resources;
    Random random;
    uint32_t tick;
    /* Only the command system reads the commands of the running tick. */
    const Command* tickCommands;
    uint32_t tickCommandCount;
    /*
     * The events of the last tick in the order in which they happened. A
     * tick that has more than WORLD_MAX_EVENTS counts the rest as lost.
     */
    WorldEvent* events;
    uint32_t eventCount;
    uint32_t lostEventCount;
    /* The projectiles in flight, in the order they were fired, and the next serial number. */
    Projectile* projectiles;
    uint32_t projectileCount;
    uint32_t nextProjectileSerial;
    /*
     * The fog of war: when it is on, each player sees only what its
     * entities see, and the visibility holds the Visibility bits of every
     * cell for every player, one map's worth of cells after another. The
     * counts of explored cells stand for the grid in the state hash.
     */
    bool fogOfWar;
    uint8_t* visibility;
    uint32_t exploredCounts[WORLD_MAX_PLAYERS];
    /* The ground's height at the middle of every cell, which sight over hills compares. */
    Fixed* cellHeights;
    /* Whether any corner of the map lies above or below zero. */
    bool hasHeights;
    /*
     * Whether hills hide what lies behind them. A game saved or recorded
     * before sight followed the heights goes on without it, as it was
     * played; every new game has it.
     */
    bool heightsBlockSight;
    /*
     * Whether entities that wait for their route walk legs toward their
     * goal meanwhile. Games saved or recorded before they did go on with
     * them standing, as they were played; every new game has it.
     */
    bool waitingUnitsWalk;
} World;

/*
 * Creates a world for the map described by its size and its terrain
 * classes, row by row from the southern edge, for the given number of
 * players. The definitions are copied. It returns false when memory runs
 * out or the arguments are out of range, such as an edge longer than
 * WORLD_MAX_EDGE, and nothing needs to be destroyed in that case.
 */
bool worldCreate(World* world, const GameDefinitions* definitions, uint32_t width, uint32_t height,
                 const uint8_t* terrain, uint32_t playerCount, uint64_t seed);

/* Releases all memory of the world. */
void worldDestroy(World* world);

/*
 * Puts the resources of the map into the cells before the first tick. The
 * arrays hold the resource type and the amount of every cell, in the order
 * of the cells, where an amount of zero means none. Every cell may hold
 * resources, and the index of the fields is built from them. Since the
 * list has room for every cell, it always returns true.
 */
bool worldSetResources(World* world, const uint8_t* types, const uint16_t* amounts);

/*
 * Puts the heights of the map's corners into the world before the first
 * tick, laid down as terrainHeight.h describes, and works out the height
 * at every cell's middle, which sight compares. Entities stand on the
 * ground: a spawned entity takes the height of its place, and moving
 * entities follow the ground after every tick's movement.
 */
void worldSetHeights(World* world, const Fixed* cornerHeights);

/*
 * Turns the fog of war on or off before the first tick; a world starts with
 * it off, which lets every player see everything. Turning it on lets each
 * player see at once what its entities see.
 */
void worldSetFogOfWar(World* world, bool fogOfWar);

/* Tells whether the player sees the cell (x, y) now: always without the fog of war. */
bool worldCellSeen(const World* world, uint8_t player, int32_t x, int32_t y);

/* Tells whether the player has ever seen the cell (x, y): always without the fog of war. */
bool worldCellExplored(const World* world, uint8_t player, int32_t x, int32_t y);

/*
 * Tells whether the player sees the entity: always its own, and another's
 * when it sees the entity's cell, or any cell of a building's footprint.
 */
bool worldEntitySeen(const World* world, uint8_t player, Handle entity);

/*
 * Reveals a rectangle of cells to a player for good, as a mission may, or
 * to every player when the player is WORLD_MAX_PLAYERS or more.
 */
void worldReveal(World* world, uint8_t player, int32_t x, int32_t y, int32_t width, int32_t height);

/*
 * Writes the Visibility bits of every cell for the player into the output,
 * which holds a byte per cell, as the renderer of the player's view needs
 * them; without the fog of war every cell is seen and explored.
 */
void worldPublishVisibility(const World* world, uint8_t player, uint8_t* cells);

/*
 * A player's view as worldPublishVisibility writes it, for the parts of the
 * engine that only read snapshots: the renderer, the interface and the
 * audio. Without cells, as in a replay that shows everything, every place
 * is seen.
 */
typedef struct VisibilityView {
    const uint8_t* cells;
    uint32_t width;
    uint32_t height;
} VisibilityView;

/* Tells whether the view sees the place now. */
bool visibilitySeenAt(const VisibilityView* view, Fixed x, Fixed y);

/* Tells whether the view sees an entity of the type at the place: a building by any of its cells.
 */
bool visibilitySeesEntity(const VisibilityView* view, const EntityDefinition* type,
                          WorldPosition position);

/*
 * Tells whether the player may place a building of the entity type with
 * the centre of its footprint at the position. Every cell of the footprint
 * must lie on the map, be buildable, hold no resources and be free of
 * buildings and units, and the footprint must lie within the placement
 * distance of the rules from a building that the player already has.
 */
bool worldCanPlace(const World* world, uint8_t player, uint16_t entityType, WorldPosition position);

/*
 * How worldCreateBuilding puts a building on the map. A building under
 * construction appears as a placed one does: it reports that it was
 * finished, so the renderer raises it from the ground and the audio plays
 * the placing sound, and it brings its free unit. A building that is not
 * under construction stands at once, as the buildings of a map do at the
 * start, without an event and without a free unit. When the rules are
 * kept, the cells must be buildable and the building must lie within the
 * placement distance of one of its owner's buildings, as for a player.
 */
typedef struct BuildingCreation {
    bool underConstruction;
    bool keepRules;
} BuildingCreation;

/*
 * Creates a building of the entity type for the owner whose footprint has
 * its south-western cell at (x, y), for missions that build outside the
 * factories, and returns its handle. Whatever the rules, the footprint
 * must lie on the map and its cells must hold no building, no resource
 * left and no unit on the ground, because a building there would trap
 * units or bury a field. It returns HANDLE_NONE when the type is no
 * building, the place is refused or the world is full. Nothing is paid.
 */
Handle worldCreateBuilding(World* world, uint16_t entityType, uint8_t owner, int32_t x, int32_t y,
                           BuildingCreation creation);

/*
 * Adds an entity of the given type for a player and returns its handle, or
 * HANDLE_NONE when the world is full or an argument is out of range.
 */
Handle worldSpawn(World* world, uint16_t entityType, uint8_t owner, WorldPosition position,
                  Angle facing);

/*
 * Adds a unit of the given type for a player in the free cell nearest to
 * the cell (x, y), within WORLD_SPAWN_RINGS rings of cells around it, that
 * its movement class can enter. The rings are searched from the inside
 * out, and each ring row by row from the south-west, so the choice is the
 * same on every machine. It returns the new unit's handle, or HANDLE_NONE
 * when the type cannot move, no cell is free or the world is full.
 */
Handle worldSpawnNear(World* world, uint16_t entityType, uint8_t owner, int32_t x, int32_t y,
                      Angle facing);

/*
 * Advances the world by one tick. The commands must be in the order of
 * application, and invalid commands are ignored, as described in
 * inputAndCommands.md. The tick starts by forgetting the events of the
 * previous one.
 */
void worldTick(World* world, const Command* commands, uint32_t commandCount);

/*
 * Checks a command and applies it at once, outside a tick, as the actions
 * of a mission script do; luaScripting.md lets missions act inside the
 * simulation. The checks are the same as for the commands of a tick, and
 * the command's tick and sequence number are ignored. It returns false when
 * the command was ignored as a whole.
 */
bool worldApplyCommand(World* world, const Command* command);

/* Returns the record of a live entity, or NULL when the handle is stale. */
EntityRecord* worldEntity(const World* world, Handle entity);

/* Returns the state hash of the whole world. */
uint64_t worldHash(const World* world);

/* Writes the description of the world for renderers into a snapshot. */
void worldPublish(const World* world, WorldSnapshot* snapshot);

/*
 * Writes the simulation section of a saved game, everything that later
 * ticks read, as worldState.c describes. The section's version is
 * WORLD_STATE_VERSION.
 */
void worldSave(const World* world, ByteWriter* writer);

/*
 * Restores a simulation section of the given version into a world that
 * was created for the same definitions, map and players, whatever it has
 * done since. It returns false when the version is unknown, the section
 * belongs to another kind of world, or its bytes are malformed; the world
 * is then half restored and must be destroyed.
 */
bool worldRestore(World* world, uint32_t version, ByteReader* reader);
