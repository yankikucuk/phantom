#include "phantom/opponent.h"

#include "strategy/opponent/opponentActions.h"
#include "strategy/simulation/worldQueries.h"

#include <string.h>

/*
 * The public functions of computer opponents in C. Each one hands its
 * arguments to the runtime's shared question or order, as the Lua
 * interface of mods does, and records a refusal as the opponent's latest
 * error instead of raising one.
 */

_Static_assert(sizeof((PhantomFactory){0}.queue) / sizeof(const char*) == DEFINITIONS_MAX_QUEUE,
               "a public factory holds as many orders as a factory of the simulation");
_Static_assert((int)PHANTOM_EASY == (int)OPPONENT_EASY && (int)PHANTOM_HARD == (int)OPPONENT_HARD,
               "the public difficulties match the runtime's");

static Opponent* runtimeOf(PhantomOpponent* opponent) {
    return (Opponent*)opponent;
}

static const Opponent* readRuntimeOf(const PhantomOpponent* opponent) {
    return (const Opponent*)opponent;
}

/* Records the refusal of a function, and tells whether it was done. */
static bool done(const PhantomOpponent* opponent, const char* action, const char* refusal) {
    if (refusal != NULL) {
        opponentRecordRefusal((Opponent*)opponent, action, refusal);
    }
    return refusal == NULL;
}

/* Finds the type of the name, or records that there is none and returns -1. */
static int32_t typeNamed(const PhantomOpponent* opponent, const char* action, const char* name) {
    int32_t type = opponentFindType(readRuntimeOf(opponent), name);
    if (type < 0) {
        done(opponent, action, "no entity type has this name");
    }
    return type;
}

static const EntityDefinition* definitionOf(const PhantomOpponent* opponent, int32_t type) {
    return &opponentWorld(readRuntimeOf(opponent))->definitions.entityTypes[type];
}

static PhantomOpponentUnit publicUnit(const Opponent* opponent, const OpponentUnit* unit) {
    return (PhantomOpponentUnit){
        .id = unit->id,
        .type = opponentWorld(opponent)->definitions.entityTypes[unit->type].name,
        .owner = unit->owner,
        .x = unit->x,
        .y = unit->y,
        .health = unit->health,
        .maxHealth = unit->maxHealth,
        .building = unit->building,
        .moving = unit->moving,
        .hasTarget = unit->hasTarget,
    };
}

int phantomOpponentPlayer(const PhantomOpponent* opponent) {
    return opponentPlayer(readRuntimeOf(opponent)) + 1;
}

PhantomDifficulty phantomOpponentDifficulty(const PhantomOpponent* opponent) {
    return (PhantomDifficulty)opponentDifficulty(readRuntimeOf(opponent));
}

uint32_t phantomOpponentTick(const PhantomOpponent* opponent) {
    return opponentWorld(readRuntimeOf(opponent))->tick;
}

uint32_t phantomOpponentTicksPerSecond(const PhantomOpponent* opponent) {
    return opponentWorld(readRuntimeOf(opponent))->definitions.ticksPerSecond;
}

int64_t phantomOpponentRandom(PhantomOpponent* opponent, int64_t low, int64_t high) {
    int64_t result = low;
    done(opponent, "phantomOpponentRandom",
         opponentRandomBetween(runtimeOf(opponent), low, high, &result));
    return result;
}

void phantomOpponentMapSize(const PhantomOpponent* opponent, int* width, int* height) {
    const World* world = opponentWorld(readRuntimeOf(opponent));
    *width = (int)world->grid.width;
    *height = (int)world->grid.height;
}

bool phantomOpponentExplored(const PhantomOpponent* opponent, int x, int y) {
    const Opponent* runtime = readRuntimeOf(opponent);
    return worldCellExplored(opponentWorld(runtime), opponentPlayer(runtime), x, y);
}

bool phantomOpponentSeen(const PhantomOpponent* opponent, int x, int y) {
    const Opponent* runtime = readRuntimeOf(opponent);
    return worldCellSeen(opponentWorld(runtime), opponentPlayer(runtime), x, y);
}

bool phantomOpponentTypeInfo(const PhantomOpponent* opponent, const char* type,
                             PhantomTypeInfo* info) {
    int32_t number = typeNamed(opponent, "phantomOpponentTypeInfo", type);
    if (number < 0) {
        return false;
    }
    const World* world = opponentWorld(readRuntimeOf(opponent));
    const EntityDefinition* definition = definitionOf(opponent, number);
    uint32_t components = definition->components;
    bool building = (components & COMPONENT_BUILDING) != 0;
    bool armed = (components & COMPONENT_WEAPON) != 0;
    *info = (PhantomTypeInfo){
        .name = definition->name,
        .building = building,
        .factory = (components & COMPONENT_FACTORY) != 0,
        .harvester = (components & COMPONENT_HARVESTER) != 0,
        .refinery = (components & COMPONENT_REFINERY) != 0,
        .armed = armed,
        .moves = (components & COMPONENT_MOVEMENT) != 0,
        .buildable = definition->buildable,
        .health = fixedFloor(definition->health.maximum),
        .width = building ? definition->building.width : 0,
        .height = building ? definition->building.height : 0,
        .power = building ? definition->building.power : 0,
        .range = armed ? fixedFloor(definition->weapon.range) : 0,
        .firepower = worldTypeFirepower(world, (uint16_t)number),
    };
    return true;
}

uint32_t phantomOpponentTypeCost(const PhantomOpponent* opponent, const char* type,
                                 const char* resource) {
    int32_t number = typeNamed(opponent, "phantomOpponentTypeCost", type);
    int32_t kind = opponentFindResource(readRuntimeOf(opponent), resource);
    if (number < 0 || kind < 0) {
        if (number >= 0) {
            done(opponent, "phantomOpponentTypeCost", "no resource has this name");
        }
        return 0;
    }
    return definitionOf(opponent, number)->build.cost[kind];
}

/* Tells whether the type of the second name lies in a set of types of the first type. */
static bool typeInSet(const PhantomOpponent* opponent, const char* action, const char* type,
                      const char* member, bool producers) {
    int32_t number = typeNamed(opponent, action, type);
    int32_t other = number >= 0 ? typeNamed(opponent, action, member) : -1;
    if (other < 0) {
        return false;
    }
    const EntityDefinition* definition = definitionOf(opponent, number);
    EntityTypeSet set = producers ? definition->build.producers : definition->build.prerequisites;
    return (set & (EntityTypeSet)1 << other) != 0;
}

bool phantomOpponentTypeProducedBy(const PhantomOpponent* opponent, const char* type,
                                   const char* producer) {
    return typeInSet(opponent, "phantomOpponentTypeProducedBy", type, producer, true);
}

bool phantomOpponentTypeRequires(const PhantomOpponent* opponent, const char* type,
                                 const char* building) {
    return typeInSet(opponent, "phantomOpponentTypeRequires", type, building, false);
}

/* The array that a question fills, and how many entities it found. */
typedef struct UnitArray {
    const Opponent* opponent;
    PhantomOpponentUnit* units;
    PhantomFactory* factories;
    size_t capacity;
    size_t count;
} UnitArray;

static void collectUnit(void* context, const OpponentUnit* unit) {
    UnitArray* array = context;
    if (array->units != NULL && array->count < array->capacity) {
        array->units[array->count] = publicUnit(array->opponent, unit);
    }
    array->count++;
}

static void collectFactory(void* context, const OpponentFactory* factory) {
    UnitArray* array = context;
    if (array->factories != NULL && array->count < array->capacity) {
        const World* world = opponentWorld(array->opponent);
        PhantomFactory* listed = &array->factories[array->count];
        *listed = (PhantomFactory){
            .unit = publicUnit(array->opponent, &factory->unit),
            .queueCount = (int)factory->queueCount,
            .ready = factory->ready,
            .primary = factory->primary,
        };
        for (uint32_t position = 0; position < factory->queueCount; position++) {
            listed->queue[position] = world->definitions.entityTypes[factory->queue[position]].name;
        }
    }
    array->count++;
}

static size_t listUnits(const PhantomOpponent* opponent, bool own, PhantomOpponentUnit* units,
                        size_t capacity) {
    const Opponent* runtime = readRuntimeOf(opponent);
    UnitArray array = {runtime, units, NULL, capacity, 0};
    opponentListUnits(runtime, own, (OpponentVisitor){collectUnit, NULL, &array});
    return array.count;
}

size_t phantomOpponentMyUnits(const PhantomOpponent* opponent, PhantomOpponentUnit* units,
                              size_t capacity) {
    return listUnits(opponent, true, units, capacity);
}

size_t phantomOpponentEnemies(const PhantomOpponent* opponent, PhantomOpponentUnit* units,
                              size_t capacity) {
    return listUnits(opponent, false, units, capacity);
}

bool phantomOpponentUnit(const PhantomOpponent* opponent, uint32_t id, PhantomOpponentUnit* unit) {
    const Opponent* runtime = readRuntimeOf(opponent);
    OpponentUnit found = {0};
    if (!opponentUnitById(runtime, id, &found)) {
        return false;
    }
    *unit = publicUnit(runtime, &found);
    return true;
}

uint32_t phantomOpponentResources(const PhantomOpponent* opponent, const char* resource) {
    const Opponent* runtime = readRuntimeOf(opponent);
    int32_t kind = opponentFindResource(runtime, resource);
    if (kind < 0) {
        done(opponent, "phantomOpponentResources", "no resource has this name");
        return 0;
    }
    return opponentWorld(runtime)->players[opponentPlayer(runtime)].stock[kind];
}

void phantomOpponentPower(const PhantomOpponent* opponent, int* made, int* used) {
    const Opponent* runtime = readRuntimeOf(opponent);
    const PlayerEconomy* economy = &opponentWorld(runtime)->players[opponentPlayer(runtime)];
    *made = (int)economy->powerMade;
    *used = (int)economy->powerUsed;
}

size_t phantomOpponentFactories(const PhantomOpponent* opponent, PhantomFactory* factories,
                                size_t capacity) {
    const Opponent* runtime = readRuntimeOf(opponent);
    UnitArray array = {runtime, NULL, factories, capacity, 0};
    opponentListFactories(runtime, (OpponentVisitor){NULL, collectFactory, &array});
    return array.count;
}

bool phantomOpponentCanProduce(const PhantomOpponent* opponent, const char* type) {
    int32_t number = typeNamed(opponent, "phantomOpponentCanProduce", type);
    return number >= 0 && opponentCanProduce(readRuntimeOf(opponent), (uint16_t)number);
}

bool phantomOpponentFindPlacement(const PhantomOpponent* opponent, const char* type, int x, int y,
                                  int reach, int* footprintX, int* footprintY) {
    int32_t number = typeNamed(opponent, "phantomOpponentFindPlacement", type);
    bool found = false;
    int32_t foundX = 0;
    int32_t foundY = 0;
    if (number < 0 || !done(opponent, "phantomOpponentFindPlacement",
                            opponentFindPlacement(readRuntimeOf(opponent), (uint16_t)number, x, y,
                                                  reach, &found, &foundX, &foundY))) {
        return false;
    }
    if (found) {
        *footprintX = foundX;
        *footprintY = foundY;
    }
    return found;
}

bool phantomOpponentNearestResource(const PhantomOpponent* opponent, int x, int y,
                                    const char* resource, int* cellX, int* cellY,
                                    uint32_t* amount) {
    const Opponent* runtime = readRuntimeOf(opponent);
    int32_t kind = -1;
    if (resource != NULL) {
        kind = opponentFindResource(runtime, resource);
        if (kind < 0) {
            return done(opponent, "phantomOpponentNearestResource", "no resource has this name");
        }
    }
    bool found = false;
    int32_t foundX = 0;
    int32_t foundY = 0;
    uint32_t left = 0;
    if (!done(opponent, "phantomOpponentNearestResource",
              opponentNearestResource(runtime, x, y, kind, &found, &foundX, &foundY, &left)) ||
        !found) {
        return false;
    }
    *cellX = foundX;
    *cellY = foundY;
    *amount = left;
    return true;
}

uint32_t phantomOpponentThreat(PhantomOpponent* opponent, int x, int y, int radius) {
    uint32_t threat = 0;
    done(opponent, "phantomOpponentThreat",
         opponentThreatAt(runtimeOf(opponent), x, y, radius, &threat));
    return threat;
}

int phantomOpponentRouteDistance(PhantomOpponent* opponent, const char* type, int fromX, int fromY,
                                 int toX, int toY) {
    int32_t number = typeNamed(opponent, "phantomOpponentRouteDistance", type);
    int32_t distance = -1;
    if (number >= 0) {
        done(opponent, "phantomOpponentRouteDistance",
             opponentRouteDistance(runtimeOf(opponent), (uint16_t)number, fromX, fromY, toX, toY,
                                   &distance));
    }
    return distance;
}

bool phantomOpponentProduce(PhantomOpponent* opponent, const char* type) {
    int32_t number = typeNamed(opponent, "phantomOpponentProduce", type);
    return number >= 0 && opponentProduce(runtimeOf(opponent), (uint16_t)number);
}

bool phantomOpponentPlace(PhantomOpponent* opponent, const char* type, int x, int y) {
    int32_t number = typeNamed(opponent, "phantomOpponentPlace", type);
    bool placed = false;
    return number >= 0 &&
           done(opponent, "phantomOpponentPlace",
                opponentPlace(runtimeOf(opponent), (uint16_t)number, x, y, &placed)) &&
           placed;
}

/* Tells whether a list of ids can be read, and records why not. */
static bool readableIds(PhantomOpponent* opponent, const char* action, const uint32_t* ids,
                        size_t count) {
    if ((ids == NULL && count > 0) || count > WORLD_MAX_ENTITIES) {
        return done(opponent, action, "the ids are missing or too many");
    }
    return true;
}

bool phantomOpponentMove(PhantomOpponent* opponent, const uint32_t* ids, size_t count, int x,
                         int y) {
    return readableIds(opponent, "phantomOpponentMove", ids, count) &&
           done(opponent, "phantomOpponentMove",
                opponentMove(runtimeOf(opponent), ids, (uint32_t)count, x, y));
}

bool phantomOpponentAttackMove(PhantomOpponent* opponent, const uint32_t* ids, size_t count, int x,
                               int y) {
    return readableIds(opponent, "phantomOpponentAttackMove", ids, count) &&
           done(opponent, "phantomOpponentAttackMove",
                opponentAttackMove(runtimeOf(opponent), ids, (uint32_t)count, x, y));
}

void phantomOpponentAttack(PhantomOpponent* opponent, const uint32_t* ids, size_t count,
                           uint32_t target) {
    if (readableIds(opponent, "phantomOpponentAttack", ids, count)) {
        opponentAttack(runtimeOf(opponent), ids, (uint32_t)count, target);
    }
}

bool phantomOpponentHarvest(PhantomOpponent* opponent, const uint32_t* ids, size_t count, int x,
                            int y) {
    return readableIds(opponent, "phantomOpponentHarvest", ids, count) &&
           done(opponent, "phantomOpponentHarvest",
                opponentHarvest(runtimeOf(opponent), ids, (uint32_t)count, x, y));
}

void phantomOpponentSell(PhantomOpponent* opponent, uint32_t building) {
    opponentSell(runtimeOf(opponent), building);
}

void phantomOpponentRepair(PhantomOpponent* opponent, uint32_t building) {
    opponentRepair(runtimeOf(opponent), building);
}
