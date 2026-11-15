#include "strategy/simulation/systems.h"

#include <string.h>

/*
 * The harvest system runs the round of every harvester. A harvester looks
 * for the field nearest to its search point that holds its resource,
 * drives there and gathers until it is full or the field is empty, then
 * drives to the nearest refinery of its owner that takes the resource,
 * unloads, which credits the owner, and sets out for its last field
 * again. Fields are found through the index of the fields, square by
 * square outward from the harvester, which happens only when a harvester
 * changes its task, never on every tick.
 * Routes come from the route system like those of any other unit.
 *
 * Harvesters spread over a field: a harvester takes the nearest cell that
 * no other harvester heads for or gathers from, and shares a cell only
 * when every cell of its resource is taken. A resource that regrows fills
 * every one of its cells back toward the amount the map gave it, at its
 * rate, on the ticks where the rate adds a whole unit.
 */

/* A harvester that finds nothing to do looks again after this many seconds. */
static const uint32_t RETRY_SECONDS = 2;

/* A harvester gathers from a field whose centre lies this close to it. */
static const Fixed GATHER_REACH = FIXED_ONE + FIXED_ONE / 2;

static const EntityDefinition* typeOf(const World* world, uint32_t index) {
    return &world->definitions.entityTypes[world->entityTypes[index]];
}

static WorldPosition fieldCentre(const World* world, int32_t field) {
    return cellCentre(&world->grid, world->resources.cells[field], 0);
}

static bool canEnter(const World* world, uint32_t index, uint32_t cell) {
    return gridMoveCost(&world->grid, movementClassOf(world, index), cell) > 0;
}

static int64_t squaredDistance(WorldPosition from, WorldPosition to) {
    int64_t deltaX = (int64_t)to.x - from.x;
    int64_t deltaY = (int64_t)to.y - from.y;
    return deltaX * deltaX + deltaY * deltaY;
}

void indexResourceFields(World* world) {
    ResourceFields* fields = &world->resources;
    uint32_t bucketCount = fields->bucketColumns * fields->bucketRows;
    memset(fields->bucketStarts, 0, sizeof(uint32_t) * (bucketCount + 1));
    uint32_t width = world->grid.width;
    for (uint32_t slot = 0; slot < fields->count; slot++) {
        uint32_t x = fields->cells[slot] % width / WORLD_FIELD_BUCKET_EDGE;
        uint32_t y = fields->cells[slot] / width / WORLD_FIELD_BUCKET_EDGE;
        fields->bucketStarts[y * fields->bucketColumns + x + 1]++;
    }
    for (uint32_t bucket = 0; bucket < bucketCount; bucket++) {
        fields->bucketStarts[bucket + 1] += fields->bucketStarts[bucket];
    }
    /* The ends serve as cursors while the fields are filled in, and then start the next squares. */
    for (uint32_t slot = 0; slot < fields->count; slot++) {
        uint32_t x = fields->cells[slot] % width / WORLD_FIELD_BUCKET_EDGE;
        uint32_t y = fields->cells[slot] / width / WORLD_FIELD_BUCKET_EDGE;
        uint32_t bucket = y * fields->bucketColumns + x;
        fields->bucketFields[fields->bucketStarts[bucket]++] = slot;
    }
    for (uint32_t bucket = bucketCount; bucket > 0; bucket--) {
        fields->bucketStarts[bucket] = fields->bucketStarts[bucket - 1];
    }
    fields->bucketStarts[0] = 0;
}

static bool isClaimed(const ResourceFields* fields, uint32_t field) {
    return (fields->claimMarks[field / 8] & (1U << (field % 8))) != 0;
}

/*
 * The slots of every harvester, dying ones too, in rising order, gathered
 * once at the start of a pass of the harvest system. No entity appears or
 * goes during the pass, so the list holds the harvesters that a walk over
 * every slot would find, without a lookup of every slot for every search.
 */
typedef struct HarvesterList {
    uint32_t count;
    uint16_t slots[WORLD_MAX_ENTITIES];
} HarvesterList;

/*
 * Sets or clears the claim marks of the fields that every harvester but
 * the one in the slot heads for or gathers from. The marks are set before
 * a search and cleared after it, which costs a walk over the harvesters
 * rather than over every field.
 */
static void markClaims(World* world, const HarvesterList* harvesters, uint32_t index,
                       bool claimed) {
    uint8_t* marks = world->resources.claimMarks;
    for (uint32_t number = 0; number < harvesters->count; number++) {
        uint32_t other = harvesters->slots[number];
        if (other == index) {
            continue;
        }
        const Harvester* harvester = &world->harvesters[other];
        bool claiming =
            harvester->state == HARVESTER_TO_FIELD || harvester->state == HARVESTER_GATHERING;
        if (claiming && harvester->field >= 0) {
            uint32_t field = (uint32_t)harvester->field;
            uint8_t bit = (uint8_t)(1U << (field % 8));
            marks[field / 8] =
                claimed ? (uint8_t)(marks[field / 8] | bit) : (uint8_t)(marks[field / 8] & ~bit);
        }
    }
}

/*
 * The best fields of a search so far: the nearest unclaimed one and the
 * nearest claimed one. A field beats another when it lies nearer, or as
 * near and earlier in the list, which is the order in which a walk over
 * the whole list would have met them, so the choice is the same however
 * the index is walked.
 */
typedef struct FieldChoice {
    int32_t best[2];
    int64_t distance[2];
} FieldChoice;

/* What a harvester's search weighs the fields of the index for. */
typedef struct FieldSearch {
    uint32_t index;
    uint8_t resource;
    WorldPosition point;
    FieldChoice choice;
} FieldSearch;

/* Weighs the fields of one square of the index for the harvester of the search. */
static void weighBucket(const World* world, uint32_t bucket, void* context) {
    FieldSearch* search = context;
    FieldChoice* choice = &search->choice;
    const ResourceFields* fields = &world->resources;
    for (uint32_t entry = fields->bucketStarts[bucket]; entry < fields->bucketStarts[bucket + 1];
         entry++) {
        uint32_t slot = fields->bucketFields[entry];
        if (fields->amounts[slot] == 0 || fields->types[slot] != search->resource ||
            !canEnter(world, search->index, fields->cells[slot])) {
            continue;
        }
        int64_t distance = squaredDistance(search->point, fieldCentre(world, (int32_t)slot));
        uint32_t claimed = isClaimed(fields, slot);
        bool nearer =
            distance < choice->distance[claimed] ||
            (distance == choice->distance[claimed] && (int32_t)slot < choice->best[claimed]);
        if (nearer) {
            choice->best[claimed] = (int32_t)slot;
            choice->distance[claimed] = distance;
        }
    }
}

/* Returns the square of the index along one axis that holds the coordinate, kept on the map. */
static int32_t bucketAlong(Fixed coordinate, uint32_t buckets) {
    int32_t bucket = fixedFloor(coordinate) / WORLD_FIELD_BUCKET_EDGE;
    if (bucket < 0) {
        return 0;
    }
    return bucket >= (int32_t)buckets ? (int32_t)buckets - 1 : bucket;
}

/* Visits the squares of the index that lie in the ring at the distance around the centre. */
static void visitRing(const World* world, int32_t centreX, int32_t centreY, int32_t ring,
                      FieldSquareVisitor visit, void* context) {
    const ResourceFields* fields = &world->resources;
    for (int32_t y = centreY - ring; y <= centreY + ring; y++) {
        bool edgeRow = y == centreY - ring || y == centreY + ring;
        int32_t step = edgeRow || ring == 0 ? 1 : 2 * ring;
        for (int32_t x = centreX - ring; x <= centreX + ring; x += step) {
            if (x >= 0 && y >= 0 && x < (int32_t)fields->bucketColumns &&
                y < (int32_t)fields->bucketRows) {
                visit(world, (uint32_t)y * fields->bucketColumns + (uint32_t)x, context);
            }
        }
    }
}

void visitFieldSquares(const World* world, WorldPosition point, const int64_t* nearest,
                       FieldSquareVisitor visit, void* context) {
    const ResourceFields* fields = &world->resources;
    int32_t centreX = bucketAlong(point.x, fields->bucketColumns);
    int32_t centreY = bucketAlong(point.y, fields->bucketRows);
    uint32_t rings =
        fields->bucketColumns > fields->bucketRows ? fields->bucketColumns : fields->bucketRows;
    for (int32_t ring = 0; ring < (int32_t)rings; ring++) {
        int64_t gap = ring > 0 ? (int64_t)(ring - 1) * WORLD_FIELD_BUCKET_EDGE * FIXED_ONE : 0;
        if (gap * gap > *nearest) {
            return;
        }
        visitRing(world, centreX, centreY, ring, visit, context);
    }
}

/*
 * Finds the field of the harvester's resource nearest to the point, which
 * the harvester can drive onto and which is not empty, preferring the
 * fields that no other harvester has claimed. Ties go to the field that
 * comes first in the list, so the choice is deterministic. The squares of
 * the index are weighed ring by ring until a ring lies farther than the
 * nearest unclaimed field found; only when every field is claimed does it
 * weigh all of them, as the whole list was before.
 */
static int32_t nearestField(World* world, const HarvesterList* harvesters, uint32_t index,
                            WorldPosition point) {
    markClaims(world, harvesters, index, true);
    FieldSearch search = {
        .index = index,
        .resource = typeOf(world, index)->harvester.resource,
        .point = point,
        .choice = {{-1, -1}, {INT64_MAX, INT64_MAX}},
    };
    visitFieldSquares(world, point, &search.choice.distance[0], weighBucket, &search);
    markClaims(world, harvesters, index, false);
    return search.choice.best[0] >= 0 ? search.choice.best[0] : search.choice.best[1];
}

static bool acceptsResource(const World* world, uint32_t refinery, uint8_t resource) {
    return (typeOf(world, refinery)->refinery.accepts & (1U << resource)) != 0;
}

/* Finds the nearest refinery of the owner that takes the resource, or returns -1 for none. */
static int32_t nearestRefinery(const World* world, uint32_t index) {
    uint8_t resource = typeOf(world, index)->harvester.resource;
    int32_t best = -1;
    int64_t bestDistance = INT64_MAX;
    for (uint32_t other = 0; other < WORLD_MAX_ENTITIES; other++) {
        const EntityRecord* record = entityAtIndex(world, other);
        if (record == NULL || record->dying || !(record->components & COMPONENT_REFINERY) ||
            world->owners[other] != world->owners[index] ||
            !acceptsResource(world, other, resource)) {
            continue;
        }
        int64_t distance = squaredDistance(world->positions[index], world->positions[other]);
        if (distance < bestDistance) {
            best = (int32_t)other;
            bestDistance = distance;
        }
    }
    return best;
}

static Footprint cellFootprint(WorldPosition position) {
    return (Footprint){fixedFloor(position.x), fixedFloor(position.y), 1, 1};
}

/*
 * Finds the cell beside the refinery's footprint that the harvester can
 * enter and that lies nearest to it. It returns GRID_OUTSIDE when the
 * refinery is closed in on every side.
 */
static uint32_t dockCell(const World* world, uint32_t index, uint32_t refinery) {
    Footprint footprint = footprintOf(typeOf(world, refinery), world->positions[refinery]);
    uint32_t best = GRID_OUTSIDE;
    int64_t bestDistance = INT64_MAX;
    for (int32_t y = footprint.y - 1; y <= footprint.y + footprint.height; y++) {
        for (int32_t x = footprint.x - 1; x <= footprint.x + footprint.width; x++) {
            uint32_t cell = gridCell(&world->grid, x, y);
            if (cell == GRID_OUTSIDE || !canEnter(world, index, cell)) {
                continue;
            }
            int64_t distance =
                squaredDistance(world->positions[index], cellCentre(&world->grid, cell, 0));
            if (distance < bestDistance) {
                best = cell;
                bestDistance = distance;
            }
        }
    }
    return best;
}

/* Lets the harvester look for its next task, at once or after a pause. */
static void seekAgain(World* world, uint32_t index, bool pause) {
    Harvester* harvester = &world->harvesters[index];
    harvester->state = HARVESTER_SEEKING;
    harvester->waitTicks =
        pause ? (uint16_t)(RETRY_SECONDS * world->definitions.ticksPerSecond) : 0;
}

static bool headForRefinery(World* world, uint32_t index) {
    int32_t refinery = nearestRefinery(world, index);
    uint32_t dock = refinery >= 0 ? dockCell(world, index, (uint32_t)refinery) : GRID_OUTSIDE;
    if (dock == GRID_OUTSIDE) {
        return false;
    }
    Harvester* harvester = &world->harvesters[index];
    harvester->refinery = poolHandleAt(&world->entities, (uint32_t)refinery);
    harvester->state = HARVESTER_TO_REFINERY;
    requestRoute(world, index, cellCentre(&world->grid, dock, 0));
    return true;
}

static bool headForField(World* world, const HarvesterList* harvesters, uint32_t index) {
    Harvester* harvester = &world->harvesters[index];
    int32_t field = nearestField(world, harvesters, index, harvester->searchPoint);
    if (field < 0) {
        return false;
    }
    harvester->field = field;
    harvester->state = HARVESTER_TO_FIELD;
    requestRoute(world, index, fieldCentre(world, field));
    return true;
}

/* A full harvester returns, and any other looks for a field first and returns what it has. */
static void seek(World* world, const HarvesterList* harvesters, uint32_t index) {
    Harvester* harvester = &world->harvesters[index];
    if (harvester->waitTicks > 0) {
        harvester->waitTicks--;
        return;
    }
    bool full = harvester->cargo >= typeOf(world, index)->harvester.capacity;
    bool found = !full && headForField(world, harvesters, index);
    if (!found && harvester->cargo > 0) {
        found = headForRefinery(world, index);
    }
    if (!found) {
        seekAgain(world, index, true);
    }
}

static bool hasArrived(const World* world, uint32_t index) {
    return world->movements[index].state == MOVEMENT_IDLE;
}

/*
 * Starts gathering when the field lies within reach and still holds some
 * resource. A field that another harvester emptied meanwhile sends the
 * harvester on to the nearest other field at once; a field that the route
 * could not reach makes it pause first, so it does not search in circles.
 */
static void arriveAtField(World* world, uint32_t index) {
    Harvester* harvester = &world->harvesters[index];
    WorldPosition position = world->positions[index];
    WorldPosition centre = fieldCentre(world, harvester->field);
    bool near = fixedLength(centre.x - position.x, centre.y - position.y) <= GATHER_REACH;
    harvester->searchPoint = position;
    if (!near) {
        seekAgain(world, index, true);
    } else if (world->resources.amounts[harvester->field] == 0) {
        seekAgain(world, index, false);
    } else {
        harvester->state = HARVESTER_GATHERING;
        harvester->searchPoint = centre;
        harvester->progress = 0;
    }
}

/*
 * Moves whole units from a fraction counter: it adds the rate, and returns
 * how many whole units it holds, at most the limit. A counter that hits
 * the limit starts over, so no fraction is carried past a full load.
 */
static uint32_t takeWholeUnits(Fixed* progress, Fixed rate, uint32_t limit) {
    *progress += rate;
    uint32_t units = (uint32_t)(*progress >> FIXED_FRACTION_BITS);
    if (units >= limit) {
        *progress = 0;
        return limit;
    }
    *progress -= (Fixed)(units << FIXED_FRACTION_BITS);
    return units;
}

static void gather(World* world, uint32_t index) {
    Harvester* harvester = &world->harvesters[index];
    const HarvesterDefinition* definition = &typeOf(world, index)->harvester;
    uint16_t* amount = &world->resources.amounts[harvester->field];
    if (*amount == 0) {
        harvester->searchPoint = world->positions[index];
        seekAgain(world, index, false);
        return;
    }
    uint32_t room = definition->capacity - harvester->cargo;
    uint32_t limit = room < *amount ? room : *amount;
    uint32_t units = takeWholeUnits(&harvester->progress, definition->gatherPerTick, limit);
    *amount = (uint16_t)(*amount - units);
    harvester->cargo = (uint16_t)(harvester->cargo + units);
    if (harvester->cargo >= definition->capacity) {
        seekAgain(world, index, false);
    } else if (*amount == 0) {
        harvester->searchPoint = world->positions[index];
        seekAgain(world, index, false);
    }
}

/* Returns the slot of the harvester's refinery while it still stands, and -1 otherwise. */
static int32_t refineryOf(const World* world, uint32_t index) {
    int32_t refinery = livingIndex(world, world->harvesters[index].refinery);
    if (refinery >= 0 && world->owners[refinery] != world->owners[index]) {
        return -1;
    }
    return refinery;
}

static void arriveAtRefinery(World* world, uint32_t index) {
    int32_t refinery = refineryOf(world, index);
    Harvester* harvester = &world->harvesters[index];
    if (refinery >= 0) {
        Footprint footprint =
            footprintOf(typeOf(world, (uint32_t)refinery), world->positions[refinery]);
        if (footprintGap(footprint, cellFootprint(world->positions[index])) == 0) {
            harvester->state = HARVESTER_UNLOADING;
            harvester->progress = 0;
            return;
        }
    }
    /* The refinery is gone or out of reach, so the harvester pauses and looks for another. */
    seekAgain(world, index, true);
}

static void unload(World* world, uint32_t index) {
    Harvester* harvester = &world->harvesters[index];
    const HarvesterDefinition* definition = &typeOf(world, index)->harvester;
    if (refineryOf(world, index) < 0) {
        seekAgain(world, index, false);
        return;
    }
    uint32_t units =
        takeWholeUnits(&harvester->progress, definition->unloadPerTick, harvester->cargo);
    uint32_t amounts[DEFINITIONS_MAX_RESOURCES] = {0};
    amounts[definition->resource] = units;
    creditPlayer(world, world->owners[index], amounts);
    harvester->cargo = (uint16_t)(harvester->cargo - units);
    if (harvester->cargo == 0) {
        /* The search point still lies at the last field, so the harvester goes back there. */
        seekAgain(world, index, false);
    }
}

/*
 * Runs one step of the harvester's round. A harvester that has just
 * finished a task looks for the next one in the same tick, so no tick is
 * lost between gathering, driving and unloading.
 */
static void runHarvester(World* world, const HarvesterList* harvesters, uint32_t index) {
    Harvester* harvester = &world->harvesters[index];
    uint8_t before = harvester->state;
    switch (before) {
    case HARVESTER_SEEKING:
        seek(world, harvesters, index);
        break;
    case HARVESTER_TO_FIELD:
        if (hasArrived(world, index)) {
            arriveAtField(world, index);
        }
        break;
    case HARVESTER_GATHERING:
        gather(world, index);
        break;
    case HARVESTER_TO_REFINERY:
        if (hasArrived(world, index)) {
            arriveAtRefinery(world, index);
        }
        break;
    case HARVESTER_UNLOADING:
        unload(world, index);
        break;
    default:
        break;
    }
    if (before != HARVESTER_SEEKING && harvester->state == HARVESTER_SEEKING &&
        harvester->waitTicks == 0) {
        seek(world, harvesters, index);
    }
}

/*
 * Returns the whole units that the rate adds on this tick: the units grown
 * by the end of the tick less those grown by its start, so the fields grow
 * by exactly the rate over time without keeping any fraction.
 */
static uint32_t unitsGrownThisTick(Fixed rate, uint32_t tick, uint32_t ticksPerSecond) {
    uint64_t perTickDivisor = (uint64_t)ticksPerSecond << FIXED_FRACTION_BITS;
    uint64_t before = (uint64_t)rate * tick / perTickDivisor;
    uint64_t after = (uint64_t)rate * (tick + 1) / perTickDivisor;
    return (uint32_t)(after - before);
}

/* Lets every field of a resource that regrows grow back toward its capacity. */
static void regrowFields(World* world) {
    ResourceFields* fields = &world->resources;
    for (uint32_t resource = 0; resource < world->definitions.resourceCount; resource++) {
        uint32_t units = unitsGrownThisTick(world->definitions.resources[resource].regrowth,
                                            world->tick, world->definitions.ticksPerSecond);
        for (uint32_t slot = 0; units > 0 && slot < fields->count; slot++) {
            if (fields->types[slot] != resource) {
                continue;
            }
            uint32_t grown = (uint32_t)fields->amounts[slot] + units;
            fields->amounts[slot] =
                (uint16_t)(grown < fields->capacities[slot] ? grown : fields->capacities[slot]);
        }
    }
}

void harvestResources(World* world) {
    regrowFields(world);
    /* The list takes 8 KB of the stack, which keeps the system free of shared state. */
    HarvesterList harvesters;
    harvesters.count = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record != NULL && (record->components & COMPONENT_HARVESTER)) {
            harvesters.slots[harvesters.count++] = (uint16_t)index;
        }
    }
    for (uint32_t number = 0; number < harvesters.count; number++) {
        uint32_t index = harvesters.slots[number];
        if (!entityAtIndex(world, index)->dying) {
            runHarvester(world, &harvesters, index);
        }
    }
}
