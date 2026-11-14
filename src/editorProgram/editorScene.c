#include "editorProgram/editorScene.h"

#include "core/handle.h"

#include <string.h>

/* Blends two heights by a share from 0 to FIXED_ONE. */
static Fixed blendHeights(Fixed from, Fixed to, Fixed share) {
    return from + fixedMultiply(to - from, share);
}

Fixed editorSceneHeightAt(const GameMap* map, Fixed x, Fixed y) {
    Fixed largestX = (Fixed)map->width * FIXED_ONE - 1;
    Fixed largestY = (Fixed)map->height * FIXED_ONE - 1;
    x = x < 0 ? 0 : (x > largestX ? largestX : x);
    y = y < 0 ? 0 : (y > largestY ? largestY : y);
    uint32_t column = (uint32_t)(x >> FIXED_FRACTION_BITS);
    uint32_t row = (uint32_t)(y >> FIXED_FRACTION_BITS);
    Fixed shareX = x & (FIXED_ONE - 1);
    Fixed shareY = y & (FIXED_ONE - 1);
    size_t corners = (size_t)map->width + 1;
    const Fixed* south = map->cornerHeights + (size_t)row * corners + column;
    const Fixed* north = south + corners;
    Fixed southHeight = blendHeights(south[0], south[1], shareX);
    Fixed northHeight = blendHeights(north[0], north[1], shareX);
    return blendHeights(southHeight, northHeight, shareY);
}

void editorSceneSnapshot(const EditorDocument* document, WorldSnapshot* snapshot) {
    const GameMap* map = &document->map;
    const GameDefinitions* definitions = document->definitions;
    snapshot->tick = 0;
    snapshot->entityCount = 0;
    snapshot->factoryCount = 0;
    snapshot->eventCount = 0;
    snapshot->playerCount = map->playerCount;
    memset(snapshot->players, 0, sizeof snapshot->players);
    for (uint32_t number = 0; number < map->unitCount && number < WORLD_MAX_ENTITIES; number++) {
        const MapUnit* unit = &map->units[number];
        const EntityDefinition* type = &definitions->entityTypes[unit->entityType];
        snapshot->entities[snapshot->entityCount++] = (EntityView){
            /* The handles only have to differ and rise, as the renderer pairs snapshots by them. */
            .entity = handleMake(number, 1),
            .position = {unit->x, unit->y, editorSceneHeightAt(map, unit->x, unit->y)},
            .facing = unit->facing,
            .turretFacing = unit->facing,
            .owner = unit->player,
            .entityType = unit->entityType,
            .health = type->health.maximum,
        };
    }
    uint32_t fieldCount =
        map->fieldCount < WORLD_MAX_RESOURCE_CELLS ? map->fieldCount : WORLD_MAX_RESOURCE_CELLS;
    snapshot->resourceCount = fieldCount;
    for (uint32_t field = 0; field < fieldCount; field++) {
        snapshot->resourceAmounts[field] = map->resourceAmounts[map->fieldCells[field]];
    }
}

uint32_t editorSceneAreaFrames(const GameMap* map, const char* highlighted, Color color,
                               Color highlightColor, RenderGroundFrame* frames) {
    for (uint32_t number = 0; number < map->areaCount; number++) {
        const MapArea* area = &map->areas[number];
        bool lit = highlighted != NULL && strcmp(area->name, highlighted) == 0;
        frames[number] = (RenderGroundFrame){
            .x = (float)area->x,
            .y = (float)area->y,
            .width = (float)area->width,
            .height = (float)area->height,
            .color = lit ? highlightColor : color,
        };
    }
    return map->areaCount;
}
