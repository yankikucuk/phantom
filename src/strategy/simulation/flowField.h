#pragma once

#include "engine/core/arena.h"
#include "strategy/simulation/clusterMap.h"
#include "strategy/simulation/clusterSearch.h"
#include "strategy/simulation/routeFinding.h"
#include "strategy/simulation/routePlanner.h"

#include <stdbool.h>
#include <stdint.h>

/*
 * Flow fields let a group that heads for one goal share a single search,
 * as routeFinding.md decides. A field is computed in two steps. A reverse
 * search over the cluster graph starts at the goal and runs until it has
 * reached the cluster of every member, and the clusters along the coarse
 * routes it found form the field's corridor. A reverse search over the
 * cells of the corridor then measures, for each cell, the cost of the way
 * from there to the goal. A member asks the field for the neighbouring
 * cell that leads downhill, so a hundred units need one search instead of
 * a hundred.
 *
 * Both steps are spread over ticks within the route budget, and only one
 * field is computed at a time, in the order of the slots. A field whose
 * corridor contains a cluster that a building changed is computed again.
 */

enum {
    /* This many fields can exist at once; a group that finds no free one routes alone. */
    FLOW_FIELD_COUNT = 8,
    /* A group needs at least this many members of one movement class to share a field. */
    FLOW_FIELD_MIN_GROUP = 8,
    /* A field remembers the clusters of at most this many members, as many as a command holds. */
    FLOW_FIELD_MAX_CLUSTERS = 64,
};

typedef enum FlowFieldState {
    FLOW_FIELD_FREE,
    /* The field has its goal and members and waits for its turn. */
    FLOW_FIELD_WAITING,
    /* The search over the cluster graph looks for the corridor. */
    FLOW_FIELD_COVERING,
    /* The search over the corridor's cells measures the costs. */
    FLOW_FIELD_INTEGRATING,
    FLOW_FIELD_READY,
} FlowFieldState;

typedef struct FlowField {
    uint8_t state;
    uint8_t movementClass;
    uint32_t goalCell;
    uint32_t memberCount;
    uint32_t memberClusterCount;
    uint32_t memberClusters[FLOW_FIELD_MAX_CLUSTERS];
    /* One byte per cluster, set for the clusters of the corridor. */
    uint8_t* corridor;
    /* One cost per cell, the cost of the way to the goal, valid in the corridor's clusters. */
    uint32_t* integration;
} FlowField;

typedef struct FlowFields {
    FlowField fields[FLOW_FIELD_COUNT];
    /* The clusters that the cluster search must still reach, one byte per cluster. */
    uint8_t* wanted;
    ClusterSearch search;
    RouteFinder integrator;
    /* This is the slot of the field being computed, or minus one when none is. */
    int32_t active;
} FlowFields;

/* Returns the number of arena bytes that flowFieldsCreate needs, without alignment. */
size_t flowFieldsMemory(uint32_t cellCount, uint32_t clusterCount);

/* Takes the memory of every field from the arena. It returns false when the arena is too small. */
bool flowFieldsCreate(FlowFields* fields, Arena* arena, uint32_t cellCount, uint32_t clusterCount);

/*
 * Returns the slot of a field for the movement class and the goal cell. A
 * field that still waits for its turn with the same class and goal is
 * shared, which joins the commands of one large order. It returns -1 when
 * every slot is in use.
 */
int32_t flowFieldsRequest(FlowFields* fields, uint8_t movementClass, uint32_t goalCell);

/* Counts a member that stands in the given cluster. */
void flowFieldsJoin(FlowFields* fields, int32_t slot, uint32_t cluster);

/* Removes a member. A field without members becomes free. */
void flowFieldsLeave(FlowFields* fields, int32_t slot);

/* Continues computing the waiting fields within the budget. */
void flowFieldsWork(FlowFields* fields, const RouteContext* context, uint32_t* budget);

/* Computes again every field whose corridor touches a cluster that the last update changed. */
void flowFieldsInvalidate(FlowFields* fields, const ClusterMap* map);

/*
 * Writes the neighbour of a cell that leads to the goal most cheaply. It
 * returns false when the field is not ready, when the cell is the goal, or
 * when the field does not cover the cell.
 */
bool flowFieldNext(const FlowField* field, const RouteContext* context, uint32_t cell,
                   uint32_t* next);

/*
 * Writes the fields for a saved game: every field's goal and members, the
 * corridor of every field in use and the costs of a ready field's corridor
 * cells, which are the only costs ever read, followed by the searches of
 * the field being computed.
 */
void flowFieldsSave(const FlowFields* fields, const RouteContext* context, ByteWriter* writer);

/*
 * Restores what flowFieldsSave wrote into fields of the same grid and
 * cluster map. It returns false when the bytes are malformed or describe
 * fields outside the map.
 */
bool flowFieldsRestore(FlowFields* fields, const RouteContext* context, ByteReader* reader);
