#include "strategy/simulation/systems.h"

#include <string.h>

/*
 * The sight system and the fog of war, as fogOfWar.md describes. Each
 * player has a byte of Visibility bits for every cell. While the fog of war
 * is on, the system clears what every player sees once in
 * WORLD_SIGHT_INTERVAL ticks and marks, for each entity with sight, the
 * cells whose middle lies within its range as seen and explored for its
 * owner. On a map with heights, a cell is seen only when no ground between
 * the entity's eye and the cell's middle rises above the line between
 * them; cliffs hide nothing by their class. A cell that a mission revealed
 * counts as seen for good.
 *
 * Everything is in whole cells and fixed point, in the order of the
 * entities, so every machine sees alike. The counts of explored cells
 * change exactly when the grids do, so they stand for the grids in the
 * state hash.
 */

/*
 * Returns the middle of the cell at the coordinate in fixed point. Cells of
 * a map lie far below the limit at which fixedFromInt saturates, so the
 * plain product is the same number without a call for every cell.
 */
static int64_t cellMiddle(int32_t coordinate) {
    return (int64_t)coordinate * FIXED_ONE + FIXED_ONE / 2;
}

static uint32_t cellCountOf(const World* world) {
    return world->grid.width * world->grid.height;
}

static uint8_t* viewOf(World* world, uint8_t player) {
    return world->visibility + (size_t)player * cellCountOf(world);
}

static const uint8_t* constViewOf(const World* world, uint8_t player) {
    return world->visibility + (size_t)player * cellCountOf(world);
}

/*
 * Tells whether the ground between an eye and the middle of a cell stays
 * below the line of sight. The line runs from the eye to the ground at the
 * cell's middle and is sampled at even steps, as many as the larger of the
 * distances in cells along x and y; the ground at each sample is the height
 * at the middle of the cell the sample falls in. The eye's own cell and the
 * target cell never block. Everything is fixed point, and divisions round
 * toward zero, so every machine sees alike.
 */
static bool lineOfSight(const World* world, WorldPosition eye, Fixed eyeHeight, int32_t targetX,
                        int32_t targetY) {
    int32_t eyeX = eye.x >> FIXED_FRACTION_BITS;
    int32_t eyeY = eye.y >> FIXED_FRACTION_BITS;
    int32_t apartX = targetX > eyeX ? targetX - eyeX : eyeX - targetX;
    int32_t apartY = targetY > eyeY ? targetY - eyeY : eyeY - targetY;
    int64_t steps = apartX > apartY ? apartX : apartY;
    if (steps <= 1) {
        return true;
    }
    uint32_t width = world->grid.width;
    int64_t deltaX = cellMiddle(targetX) - eye.x;
    int64_t deltaY = cellMiddle(targetY) - eye.y;
    int64_t targetHeight = world->cellHeights[(size_t)targetY * width + (size_t)targetX];
    int64_t rise = targetHeight - eyeHeight;
    for (int64_t step = 1; step < steps; step++) {
        int32_t sampleX = (int32_t)((eye.x + deltaX * step / steps) >> FIXED_FRACTION_BITS);
        int32_t sampleY = (int32_t)((eye.y + deltaY * step / steps) >> FIXED_FRACTION_BITS);
        bool endpoint =
            (sampleX == eyeX && sampleY == eyeY) || (sampleX == targetX && sampleY == targetY);
        if (endpoint) {
            continue;
        }
        int64_t ground = world->cellHeights[(size_t)sampleY * width + (size_t)sampleX];
        if (ground > eyeHeight + rise * step / steps) {
            return false;
        }
    }
    return true;
}

/* Marks the cells within an entity's sight as seen and explored for its owner. */
static void see(World* world, uint32_t index, Fixed range) {
    uint8_t player = world->owners[index];
    uint8_t* view = viewOf(world, player);
    WorldPosition position = world->positions[index];
    bool hillsHide = world->hasHeights && world->heightsBlockSight;
    Fixed eyeHeight = position.z + world->definitions.sightEyeHeight;
    int32_t left = (position.x - range) >> FIXED_FRACTION_BITS;
    int32_t right = (position.x + range) >> FIXED_FRACTION_BITS;
    int32_t bottom = (position.y - range) >> FIXED_FRACTION_BITS;
    int32_t top = (position.y + range) >> FIXED_FRACTION_BITS;
    left = left < 0 ? 0 : left;
    bottom = bottom < 0 ? 0 : bottom;
    right = right >= (int32_t)world->grid.width ? (int32_t)world->grid.width - 1 : right;
    top = top >= (int32_t)world->grid.height ? (int32_t)world->grid.height - 1 : top;
    int64_t reach = (int64_t)range * range;
    /*
     * The width and the count live in locals: the cells are bytes, which
     * may alias anything, so every store would otherwise reload the world.
     */
    size_t width = world->grid.width;
    uint32_t explored = world->exploredCounts[player];
    for (int32_t y = bottom; y <= top; y++) {
        int64_t apartY = cellMiddle(y) - position.y;
        for (int32_t x = left; x <= right; x++) {
            int64_t apartX = cellMiddle(x) - position.x;
            if (apartX * apartX + apartY * apartY > reach) {
                continue;
            }
            if (hillsHide && !lineOfSight(world, position, eyeHeight, x, y)) {
                continue;
            }
            uint8_t* cell = &view[(size_t)y * width + (size_t)x];
            if (!(*cell & VISIBILITY_EXPLORED)) {
                explored++;
            }
            *cell |= VISIBILITY_SEEN | VISIBILITY_EXPLORED;
        }
    }
    world->exploredCounts[player] = explored;
}

void refreshSight(World* world) {
    if (!world->fogOfWar) {
        return;
    }
    /* A local pointer lets the loop run over many cells at once, as a reload per byte cannot. */
    uint8_t* visibility = world->visibility;
    uint32_t cells = cellCountOf(world) * world->playerCount;
    for (uint32_t cell = 0; cell < cells; cell++) {
        visibility[cell] &= (uint8_t)~VISIBILITY_SEEN;
    }
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        const EntityRecord* record = entityAtIndex(world, index);
        if (record == NULL || record->dying || !(record->components & COMPONENT_SIGHT)) {
            continue;
        }
        see(world, index, world->definitions.entityTypes[world->entityTypes[index]].sight.range);
    }
}

void updateSight(World* world) {
    if (world->tick % WORLD_SIGHT_INTERVAL == 0) {
        refreshSight(world);
    }
}

void worldSetFogOfWar(World* world, bool fogOfWar) {
    world->fogOfWar = fogOfWar;
    refreshSight(world);
}

static bool cellHas(const World* world, uint8_t player, int32_t x, int32_t y, uint8_t bits) {
    if (!world->fogOfWar) {
        return true;
    }
    if (player >= world->playerCount || x < 0 || y < 0 || x >= (int32_t)world->grid.width ||
        y >= (int32_t)world->grid.height) {
        return false;
    }
    return (constViewOf(world, player)[(size_t)y * world->grid.width + (size_t)x] & bits) != 0;
}

bool worldCellSeen(const World* world, uint8_t player, int32_t x, int32_t y) {
    return cellHas(world, player, x, y, VISIBILITY_SEEN | VISIBILITY_REVEALED);
}

bool worldCellExplored(const World* world, uint8_t player, int32_t x, int32_t y) {
    return cellHas(world, player, x, y, VISIBILITY_EXPLORED | VISIBILITY_REVEALED);
}

bool worldEntitySeen(const World* world, uint8_t player, Handle entity) {
    int32_t index = livingIndex(world, entity);
    if (index < 0) {
        return false;
    }
    if (!world->fogOfWar || world->owners[index] == player) {
        return true;
    }
    const EntityDefinition* type = &world->definitions.entityTypes[world->entityTypes[index]];
    WorldPosition position = world->positions[index];
    if (!(type->components & COMPONENT_BUILDING)) {
        return worldCellSeen(world, player, position.x >> FIXED_FRACTION_BITS,
                             position.y >> FIXED_FRACTION_BITS);
    }
    /* A building is seen when any cell of its footprint is. */
    int32_t width = (int32_t)type->building.width;
    int32_t height = (int32_t)type->building.height;
    int32_t left = (position.x - fixedFromInt(width) / 2) >> FIXED_FRACTION_BITS;
    int32_t bottom = (position.y - fixedFromInt(height) / 2) >> FIXED_FRACTION_BITS;
    for (int32_t y = bottom; y < bottom + height; y++) {
        for (int32_t x = left; x < left + width; x++) {
            if (worldCellSeen(world, player, x, y)) {
                return true;
            }
        }
    }
    return false;
}

void worldReveal(World* world, uint8_t player, int32_t x, int32_t y, int32_t width,
                 int32_t height) {
    for (uint32_t viewer = 0; viewer < world->playerCount; viewer++) {
        if (player < WORLD_MAX_PLAYERS && viewer != player) {
            continue;
        }
        uint8_t* view = viewOf(world, (uint8_t)viewer);
        for (int32_t row = y < 0 ? 0 : y; row < y + height && row < (int32_t)world->grid.height;
             row++) {
            for (int32_t column = x < 0 ? 0 : x;
                 column < x + width && column < (int32_t)world->grid.width; column++) {
                uint8_t* cell = &view[(size_t)row * world->grid.width + (size_t)column];
                if (!(*cell & VISIBILITY_EXPLORED)) {
                    world->exploredCounts[viewer]++;
                }
                *cell |= VISIBILITY_REVEALED | VISIBILITY_EXPLORED;
            }
        }
    }
}

static bool viewSeesCell(const VisibilityView* view, int32_t x, int32_t y) {
    if (x < 0 || y < 0 || x >= (int32_t)view->width || y >= (int32_t)view->height) {
        return false;
    }
    uint8_t bits = view->cells[(size_t)y * view->width + (size_t)x];
    return (bits & (VISIBILITY_SEEN | VISIBILITY_REVEALED)) != 0;
}

bool visibilitySeenAt(const VisibilityView* view, Fixed x, Fixed y) {
    return view == NULL || view->cells == NULL ||
           viewSeesCell(view, x >> FIXED_FRACTION_BITS, y >> FIXED_FRACTION_BITS);
}

bool visibilitySeesEntity(const VisibilityView* view, const EntityDefinition* type,
                          WorldPosition position) {
    if (view == NULL || view->cells == NULL || !(type->components & COMPONENT_BUILDING)) {
        return visibilitySeenAt(view, position.x, position.y);
    }
    int32_t width = (int32_t)type->building.width;
    int32_t height = (int32_t)type->building.height;
    int32_t left = (position.x - fixedFromInt(width) / 2) >> FIXED_FRACTION_BITS;
    int32_t bottom = (position.y - fixedFromInt(height) / 2) >> FIXED_FRACTION_BITS;
    for (int32_t y = bottom; y < bottom + height; y++) {
        for (int32_t x = left; x < left + width; x++) {
            if (viewSeesCell(view, x, y)) {
                return true;
            }
        }
    }
    return false;
}

void worldPublishVisibility(const World* world, uint8_t player, uint8_t* cells) {
    uint32_t count = cellCountOf(world);
    if (!world->fogOfWar || player >= world->playerCount) {
        memset(cells, VISIBILITY_SEEN | VISIBILITY_EXPLORED, count);
        return;
    }
    memcpy(cells, constViewOf(world, player), count);
}
