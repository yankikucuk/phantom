#include "programs/phantomEdit/editorScene.h"

#include "engine/core/handle.h"
#include "engine/terrain/terrainHeight.h"

#include <string.h>

Fixed editorSceneHeightAt(const GameMap* map, Fixed x, Fixed y) {
    return terrainHeightAt(map->cornerHeights, map->width, map->height, x, y);
}

void editorSceneSnapshot(const EditorDocument* document, WorldSnapshot* snapshot) {
    const GameMap* map = &document->map;
    const GameDefinitions* definitions = document->definitions;
    snapshot->tick = 0;
    snapshot->entityCount = 0;
    snapshot->factoryCount = 0;
    snapshot->eventCount = 0;
    snapshot->projectileCount = 0;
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
