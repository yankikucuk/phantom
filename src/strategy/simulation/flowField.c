#include "strategy/simulation/flowField.h"

#include <stdalign.h>
#include <string.h>

size_t flowFieldsMemory(uint32_t cellCount, uint32_t clusterCount) {
    size_t perField = (size_t)cellCount * sizeof(uint32_t) + clusterCount;
    return FLOW_FIELD_COUNT * perField + clusterCount + clusterSearchMemory(clusterCount) +
           routeFinderMemory(cellCount);
}

bool flowFieldsCreate(FlowFields* fields, Arena* arena, uint32_t cellCount, uint32_t clusterCount) {
    *fields = (FlowFields){.active = -1};
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        FlowField* field = &fields->fields[slot];
        field->corridor = arenaAllocate(arena, clusterCount, 1);
        field->integration = arenaAllocate(arena, sizeof(uint32_t) * cellCount, alignof(uint32_t));
        if (field->corridor == NULL || field->integration == NULL) {
            return false;
        }
    }
    fields->wanted = arenaAllocate(arena, clusterCount, 1);
    return fields->wanted != NULL && clusterSearchCreate(&fields->search, arena, clusterCount) &&
           routeFinderCreate(&fields->integrator, arena, cellCount);
}

int32_t flowFieldsRequest(FlowFields* fields, uint8_t movementClass, uint32_t goalCell) {
    for (int32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        const FlowField* field = &fields->fields[slot];
        if (field->state == FLOW_FIELD_WAITING && field->movementClass == movementClass &&
            field->goalCell == goalCell) {
            return slot;
        }
    }
    for (int32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        FlowField* field = &fields->fields[slot];
        if (field->state == FLOW_FIELD_FREE) {
            field->state = FLOW_FIELD_WAITING;
            field->movementClass = movementClass;
            field->goalCell = goalCell;
            field->memberCount = 0;
            field->memberClusterCount = 0;
            return slot;
        }
    }
    return -1;
}

void flowFieldsJoin(FlowFields* fields, int32_t slot, uint32_t cluster) {
    FlowField* field = &fields->fields[slot];
    field->memberCount++;
    for (uint32_t index = 0; index < field->memberClusterCount; index++) {
        if (field->memberClusters[index] == cluster) {
            return;
        }
    }
    /* A member whose cluster finds no room may lie outside the corridor and then routes alone. */
    if (field->memberClusterCount < FLOW_FIELD_MAX_CLUSTERS) {
        field->memberClusters[field->memberClusterCount++] = cluster;
    }
}

/* Clears the marks that the cluster search leaves on the clusters it never reached. */
static void clearWanted(FlowFields* fields, const FlowField* field) {
    for (uint32_t index = 0; index < field->memberClusterCount; index++) {
        fields->wanted[field->memberClusters[index]] = 0;
    }
}

/* Puts a field back into the queue, stopping its computation when it is the active one. */
static void restart(FlowFields* fields, int32_t slot) {
    FlowField* field = &fields->fields[slot];
    if (field->state == FLOW_FIELD_COVERING) {
        clearWanted(fields, field);
    }
    field->state = FLOW_FIELD_WAITING;
    if (fields->active == slot) {
        fields->active = -1;
    }
}

void flowFieldsLeave(FlowFields* fields, int32_t slot) {
    FlowField* field = &fields->fields[slot];
    field->memberCount--;
    if (field->memberCount == 0) {
        restart(fields, slot);
        field->state = FLOW_FIELD_FREE;
    }
}

static void charge(uint32_t* budget, uint32_t spent) {
    *budget = spent >= *budget ? 0 : *budget - spent;
}

/*
 * Starts the reverse search over the cluster graph. The nodes of the
 * goal's cluster are seeded with the cost of their way to the goal, and
 * the clusters of the members are marked as wanted.
 */
static void beginCovering(FlowFields* fields, int32_t slot, const RouteContext* context,
                          uint32_t* budget) {
    FlowField* field = &fields->fields[slot];
    ClusterSearch* search = &fields->search;
    const ClusterNode* nodes = context->clusters->layers[field->movementClass].nodes;
    clusterSearchBegin(search, context->clusters, context->grid, field->movementClass,
                       field->goalCell, true);
    RouteQuery query = {field->movementClass, field->goalCell, GRID_OUTSIDE, true,
                        clusterArea(context->clusters, context->grid, search->goalCluster)};
    charge(budget, routeSearchComplete(context->finder, context->grid, &query));
    for (uint32_t slotOfNode = 0; slotOfNode < CLUSTER_SLOTS; slotOfNode++) {
        uint32_t node = search->goalCluster * CLUSTER_SLOTS + slotOfNode;
        uint32_t cost = routeSearchCost(context->finder, nodes[node].cell);
        if (cost != ROUTE_NO_PATH) {
            clusterSearchSeed(search, context->clusters, context->grid, node, cost);
        }
    }
    search->wanted = fields->wanted;
    for (uint32_t index = 0; index < field->memberClusterCount; index++) {
        uint32_t cluster = field->memberClusters[index];
        if (cluster != search->goalCluster && !fields->wanted[cluster]) {
            fields->wanted[cluster] = 1;
            search->wantedRemaining++;
        }
    }
    field->state = FLOW_FIELD_COVERING;
}

/*
 * The corridor holds the goal's cluster and, for every member's cluster
 * that the search reached, the clusters along the coarse route from its
 * cheapest node to the goal.
 */
static void buildCorridor(FlowFields* fields, FlowField* field, const ClusterMap* map) {
    ClusterSearch* search = &fields->search;
    memset(field->corridor, 0, map->count);
    field->corridor[search->goalCluster] = 1;
    for (uint32_t index = 0; index < field->memberClusterCount; index++) {
        uint32_t cluster = field->memberClusters[index];
        uint32_t cheapest = ROUTE_NO_PATH;
        uint32_t cheapestCost = ROUTE_NO_PATH;
        for (uint32_t slot = 0; slot < CLUSTER_SLOTS; slot++) {
            uint32_t cost = clusterSearchCost(search, cluster * CLUSTER_SLOTS + slot);
            if (cost < cheapestCost) {
                cheapestCost = cost;
                cheapest = cluster * CLUSTER_SLOTS + slot;
            }
        }
        if (cheapest == ROUTE_NO_PATH) {
            continue;
        }
        uint32_t length = clusterSearchTrace(search, cheapest);
        for (uint32_t step = 0; step < length; step++) {
            field->corridor[search->chain[step] / CLUSTER_SLOTS] = 1;
        }
    }
}

/* Starts the reverse search over the cells of the corridor, from the goal outward. */
static void beginIntegrating(FlowFields* fields, FlowField* field, const RouteContext* context) {
    RouteQuery query = {
        .movementClass = field->movementClass,
        .start = field->goalCell,
        .goal = GRID_OUTSIDE,
        .reverse = true,
        .area = routeAreaOfGrid(context->grid),
    };
    query.area.clusterMask = field->corridor;
    query.area.clusterEdge = CLUSTER_EDGE;
    query.area.clusterColumns = context->clusters->columns;
    routeSearchBeginQuery(&fields->integrator, context->grid, &query);
    field->state = FLOW_FIELD_INTEGRATING;
}

/* Keeps the measured costs of the corridor's cells, which the next field's search overwrites. */
static void keepCosts(FlowFields* fields, FlowField* field, const RouteContext* context,
                      uint32_t* budget) {
    const ClusterMap* map = context->clusters;
    uint32_t copied = 0;
    for (uint32_t cluster = 0; cluster < map->count; cluster++) {
        if (!field->corridor[cluster]) {
            continue;
        }
        RouteArea area = clusterArea(map, context->grid, cluster);
        for (int32_t y = area.bottom; y <= area.top; y++) {
            for (int32_t x = area.left; x <= area.right; x++) {
                uint32_t cell = gridCell(context->grid, x, y);
                field->integration[cell] = routeSearchCost(&fields->integrator, cell);
                copied++;
            }
        }
    }
    charge(budget, copied);
    field->state = FLOW_FIELD_READY;
}

static int32_t firstWaiting(const FlowFields* fields) {
    for (int32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        if (fields->fields[slot].state == FLOW_FIELD_WAITING) {
            return slot;
        }
    }
    return -1;
}

void flowFieldsWork(FlowFields* fields, const RouteContext* context, uint32_t* budget) {
    while (*budget > 0) {
        if (fields->active < 0) {
            fields->active = firstWaiting(fields);
            if (fields->active < 0) {
                return;
            }
            beginCovering(fields, fields->active, context, budget);
        }
        FlowField* field = &fields->fields[fields->active];
        if (field->state == FLOW_FIELD_COVERING) {
            if (!clusterSearchContinue(&fields->search, context->clusters, context->grid, budget)) {
                return;
            }
            clearWanted(fields, field);
            buildCorridor(fields, field, context->clusters);
            beginIntegrating(fields, field, context);
        }
        if (!routeSearchContinue(&fields->integrator, context->grid, budget)) {
            return;
        }
        keepCosts(fields, field, context, budget);
        fields->active = -1;
    }
}

void flowFieldsInvalidate(FlowFields* fields, const ClusterMap* map) {
    for (int32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        const FlowField* field = &fields->fields[slot];
        if (field->state == FLOW_FIELD_FREE || field->state == FLOW_FIELD_WAITING) {
            continue;
        }
        /* A field still looking for its corridor has no corridor yet, so it starts over. */
        bool touched = field->state == FLOW_FIELD_COVERING;
        for (uint32_t cluster = 0; cluster < map->count && !touched; cluster++) {
            touched = map->changed[cluster] && field->corridor[cluster];
        }
        if (touched) {
            restart(fields, slot);
        }
    }
}

static bool isInCorridor(const FlowField* field, const RouteContext* context, uint32_t cell) {
    return cell != GRID_OUTSIDE &&
           field->corridor[clusterOfCell(context->clusters, context->grid, cell)] != 0;
}

bool flowFieldNext(const FlowField* field, const RouteContext* context, uint32_t cell,
                   uint32_t* next) {
    if (field->state != FLOW_FIELD_READY || cell == field->goalCell ||
        !isInCorridor(field, context, cell)) {
        return false;
    }
    const Grid* grid = context->grid;
    int32_t x = (int32_t)(cell % grid->width);
    int32_t y = (int32_t)(cell / grid->width);
    uint32_t best = ROUTE_NO_PATH;
    for (uint32_t index = 0; index < ROUTE_NEIGHBOUR_COUNT; index++) {
        int32_t stepX = ROUTE_NEIGHBOUR_X[index];
        int32_t stepY = ROUTE_NEIGHBOUR_Y[index];
        uint32_t neighbour = gridCell(grid, x + stepX, y + stepY);
        uint32_t weight = routeWeight(grid, field->movementClass, neighbour);
        bool diagonal = stepX != 0 && stepY != 0;
        if (weight == 0 || !isInCorridor(field, context, neighbour) ||
            field->integration[neighbour] == ROUTE_NO_PATH ||
            (diagonal && routeCutsCorner(grid, field->movementClass, x, y, stepX, stepY))) {
            continue;
        }
        uint32_t cost = field->integration[neighbour] +
                        weight * (diagonal ? ROUTE_DIAGONAL_STEP : ROUTE_STRAIGHT_STEP);
        if (cost < best) {
            best = cost;
            *next = neighbour;
        }
    }
    return best != ROUTE_NO_PATH;
}

/*
 * Writes or reads the costs of a ready field's corridor cells, cluster by
 * cluster, in the order that keepCosts uses.
 */
static void transferCosts(const FlowField* field, const RouteContext* context, ByteWriter* writer,
                          ByteReader* reader) {
    const ClusterMap* map = context->clusters;
    for (uint32_t cluster = 0; cluster < map->count; cluster++) {
        if (!field->corridor[cluster]) {
            continue;
        }
        RouteArea area = clusterArea(map, context->grid, cluster);
        for (int32_t y = area.bottom; y <= area.top; y++) {
            for (int32_t x = area.left; x <= area.right; x++) {
                uint32_t cell = gridCell(context->grid, x, y);
                if (writer != NULL) {
                    byteWriteNumber(writer, field->integration[cell], 4);
                } else {
                    field->integration[cell] = (uint32_t)byteReadNumber(reader, 4);
                }
            }
        }
    }
}

static void saveField(const FlowField* field, const RouteContext* context, ByteWriter* writer) {
    byteWriteNumber(writer, field->state, 1);
    byteWriteNumber(writer, field->movementClass, 1);
    byteWriteNumber(writer, field->goalCell, 4);
    byteWriteNumber(writer, field->memberCount, 4);
    byteWriteNumber(writer, field->memberClusterCount, 4);
    for (uint32_t index = 0; index < field->memberClusterCount; index++) {
        byteWriteNumber(writer, field->memberClusters[index], 4);
    }
    if (field->state != FLOW_FIELD_FREE) {
        byteWrite(writer, field->corridor, context->clusters->count);
    }
    if (field->state == FLOW_FIELD_READY) {
        transferCosts(field, context, writer, NULL);
    }
}

void flowFieldsSave(const FlowFields* fields, const RouteContext* context, ByteWriter* writer) {
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        saveField(&fields->fields[slot], context, writer);
    }
    byteWriteNumber(writer, (uint32_t)fields->active, 4);
    byteWrite(writer, fields->wanted, context->clusters->count);
    clusterSearchSave(&fields->search, writer);
    routeFinderSave(&fields->integrator, writer);
}

static bool restoreField(FlowField* field, const RouteContext* context, ByteReader* reader) {
    const ClusterMap* map = context->clusters;
    field->state = (uint8_t)byteReadNumber(reader, 1);
    field->movementClass = (uint8_t)byteReadNumber(reader, 1);
    field->goalCell = (uint32_t)byteReadNumber(reader, 4);
    field->memberCount = (uint32_t)byteReadNumber(reader, 4);
    uint64_t clusterCount = byteReadNumber(reader, 4);
    if (reader->broken || field->state > FLOW_FIELD_READY ||
        clusterCount > FLOW_FIELD_MAX_CLUSTERS) {
        return false;
    }
    field->memberClusterCount = (uint32_t)clusterCount;
    for (uint32_t index = 0; index < field->memberClusterCount; index++) {
        field->memberClusters[index] = (uint32_t)byteReadNumber(reader, 4);
        if (field->memberClusters[index] >= map->count) {
            return false;
        }
    }
    if (field->state == FLOW_FIELD_FREE) {
        return !reader->broken;
    }
    const uint8_t* corridor = byteRead(reader, map->count);
    if (corridor == NULL || field->movementClass >= map->movementClassCount ||
        field->goalCell >= context->grid->width * context->grid->height) {
        return false;
    }
    memcpy(field->corridor, corridor, map->count);
    if (field->state == FLOW_FIELD_READY) {
        transferCosts(field, context, NULL, reader);
    }
    return !reader->broken;
}

bool flowFieldsRestore(FlowFields* fields, const RouteContext* context, ByteReader* reader) {
    for (uint32_t slot = 0; slot < FLOW_FIELD_COUNT; slot++) {
        if (!restoreField(&fields->fields[slot], context, reader)) {
            return false;
        }
    }
    fields->active = (int32_t)byteReadNumber(reader, 4);
    const uint8_t* wanted = byteRead(reader, context->clusters->count);
    if (wanted == NULL || fields->active < -1 || fields->active >= FLOW_FIELD_COUNT) {
        return false;
    }
    memcpy(fields->wanted, wanted, context->clusters->count);
    /*
     * The integrator's corridor is the active field's. Without an active
     * field the integrator is not read before its next search, which sets
     * its own corridor, so any field's corridor serves.
     */
    int32_t owner = fields->active >= 0 ? fields->active : 0;
    return clusterSearchRestore(&fields->search, context->clusters, context->grid, reader,
                                fields->wanted) &&
           routeFinderRestore(&fields->integrator, context->grid, reader,
                              fields->fields[owner].corridor, CLUSTER_EDGE,
                              context->clusters->columns);
}
