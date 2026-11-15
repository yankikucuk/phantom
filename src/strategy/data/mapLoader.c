#include "strategy/data/mapLoader.h"

#include "engine/core/stateHash.h"
#include "engine/data/loader.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapDescription.h"
#include "strategy/data/mapPackage.h"
#include "strategy/data/mods.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    PLACE_CAPACITY = 96,
    PATH_CAPACITY = 512,
    /* A row is read into a buffer with room for the terminator. */
    ROW_CAPACITY = MAP_MAX_EDGE + 1,
    /* The legend lookup marks characters it has not resolved yet. */
    UNRESOLVED = -1,
    DEGREES_PER_TURN = 360,
    STEPS_PER_TURN = 65536,
};

static bool readPlayerColor(Loader* loader, const char* place, MapPlayer* player) {
    if (!loaderOpenTable(loader, place, "color")) {
        return false;
    }
    int64_t channels[3] = {0};
    bool valid = scriptLength(loader->script) == 3;
    for (uint32_t index = 0; index < 3 && valid; index++) {
        valid = scriptReadElementInteger(loader->script, index + 1, &channels[index]) ==
                    SCRIPT_READ_FOUND &&
                channels[index] >= 0 && channels[index] <= 255;
    }
    scriptClose(loader->script);
    if (!valid) {
        return loaderFail(loader, "%s: color must list red, green and blue from 0 to 255", place);
    }
    *player = (MapPlayer){
        .red = (uint8_t)channels[0], .green = (uint8_t)channels[1], .blue = (uint8_t)channels[2]};
    return true;
}

static bool readPlayers(Loader* loader, GameMap* map) {
    if (!loaderOpenTable(loader, "map", "players")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count >= 1 && count <= MAP_MAX_PLAYERS;
    if (!valid) {
        loaderFail(loader, "map: players must list from 1 to %d players", MAP_MAX_PLAYERS);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        char place[PLACE_CAPACITY];
        snprintf(place, sizeof place, "player %u", position);
        MapPlayer* player = &map->players[position - 1];
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "%s must be a table", place);
            break;
        }
        char name[MAP_NAME_CAPACITY] = {0};
        valid = loaderText(loader, place, "name", name, sizeof name) &&
                readPlayerColor(loader, place, player);
        memcpy(player->name, name, sizeof name);
        scriptClose(loader->script);
    }
    map->playerCount = count;
    scriptClose(loader->script);
    return valid;
}

/*
 * Resolves a character of the cell layer to a terrain class through the
 * legend, which is open on the script stack. The result is cached per
 * character, so the legend is read once for every character used.
 */
static int32_t resolveCharacter(Loader* loader, const GameDefinitions* definitions, int32_t* cache,
                                unsigned char character) {
    if (cache[character] != UNRESOLVED) {
        return cache[character];
    }
    char key[2] = {(char)character, '\0'};
    char className[DEFINITIONS_NAME_CAPACITY];
    if (scriptReadText(loader->script, key, className, sizeof className) != SCRIPT_READ_FOUND) {
        loaderFail(loader, "map terrain: the legend has no entry for '%c'", character);
        return UNRESOLVED;
    }
    cache[character] = definitionsFindTerrainClass(definitions, className);
    if (cache[character] < 0) {
        loaderFail(loader, "map terrain: the terrain class %s does not exist", className);
        cache[character] = UNRESOLVED;
    }
    return cache[character];
}

/*
 * Reads one row of characters, which describes the cells at height y. The
 * terrain table is the innermost open table, and the legend is opened
 * only while the characters are resolved.
 */
static bool readRow(Loader* loader, const GameDefinitions* definitions, GameMap* map,
                    int32_t* cache, uint32_t position) {
    char row[ROW_CAPACITY];
    scriptOpenField(loader->script, "rows");
    ScriptRead read = scriptReadElementText(loader->script, position, row, sizeof row);
    scriptClose(loader->script);
    if (read != SCRIPT_READ_FOUND || strlen(row) != map->width) {
        return loaderFail(loader, "map terrain: row %u must be a string of %u cells", position,
                          map->width);
    }
    uint32_t y = map->height - position;
    scriptOpenField(loader->script, "legend");
    bool valid = true;
    for (uint32_t x = 0; x < map->width && valid; x++) {
        int32_t terrainClass = resolveCharacter(loader, definitions, cache, (unsigned char)row[x]);
        valid = terrainClass != UNRESOLVED;
        map->terrain[y * map->width + x] = (uint8_t)terrainClass;
    }
    scriptClose(loader->script);
    return valid;
}

/*
 * Resolves a character of the resource layer through its legend, which is
 * open on the script stack. Each entry is a table with the resource's
 * type and the amount that every cell of that character holds.
 */
static bool readResourceEntry(Loader* loader, const GameDefinitions* definitions,
                              unsigned char character, uint8_t* type, uint16_t* amount) {
    char key[2] = {(char)character, '\0'};
    char place[PLACE_CAPACITY];
    snprintf(place, sizeof place, "map resources: legend '%c'", character);
    char typeName[DEFINITIONS_NAME_CAPACITY];
    int64_t units = 0;
    if (!loaderOpenTable(loader, place, key)) {
        return false;
    }
    bool valid = loaderText(loader, place, "type", typeName, sizeof typeName) &&
                 loaderInteger(loader, place, "amount", 1, MAP_MAX_CELL_RESOURCES, &units);
    scriptClose(loader->script);
    int32_t found = -1;
    for (uint32_t index = 0; valid && index < definitions->resourceCount; index++) {
        found = strcmp(definitions->resources[index].name, typeName) == 0 ? (int32_t)index : found;
    }
    if (valid && found < 0) {
        return loaderFail(loader, "%s: the resource %s does not exist", place, typeName);
    }
    *type = (uint8_t)found;
    *amount = (uint16_t)units;
    return valid;
}

/*
 * Reads one row of the resource layer, which describes the cells at
 * height y. A dot is a cell without resources, and every other character
 * must be in the legend.
 */
static bool readResourceRow(Loader* loader, const GameDefinitions* definitions, GameMap* map,
                            uint32_t position, uint32_t* cellCount) {
    char row[ROW_CAPACITY];
    scriptOpenField(loader->script, "rows");
    ScriptRead read = scriptReadElementText(loader->script, position, row, sizeof row);
    scriptClose(loader->script);
    if (read != SCRIPT_READ_FOUND || strlen(row) != map->width) {
        return loaderFail(loader, "map resources: row %u must be a string of %u cells", position,
                          map->width);
    }
    uint32_t y = map->height - position;
    scriptOpenField(loader->script, "legend");
    bool valid = true;
    for (uint32_t x = 0; x < map->width && valid; x++) {
        if (row[x] == '.') {
            continue;
        }
        uint32_t cell = y * map->width + x;
        valid = readResourceEntry(loader, definitions, (unsigned char)row[x],
                                  &map->resourceTypes[cell], &map->resourceAmounts[cell]);
        (*cellCount)++;
    }
    scriptClose(loader->script);
    if (valid && *cellCount > MAP_MAX_RESOURCE_CELLS) {
        return loaderFail(loader, "map resources: at most %d cells may hold resources",
                          MAP_MAX_RESOURCE_CELLS);
    }
    return valid;
}

/* Lists the cells that hold resources, in rising order. */
bool mapListFields(GameMap* map) {
    uint32_t cellCount = map->width * map->height;
    uint32_t count = 0;
    for (uint32_t cell = 0; cell < cellCount; cell++) {
        count += map->resourceAmounts[cell] > 0;
    }
    uint32_t* cells = malloc(sizeof(uint32_t) * (count > 0 ? count : 1));
    if (cells == NULL) {
        return false;
    }
    uint32_t field = 0;
    for (uint32_t cell = 0; cell < cellCount && field < count; cell++) {
        if (map->resourceAmounts[cell] > 0) {
            cells[field++] = cell;
        }
    }
    free(map->fieldCells);
    map->fieldCells = cells;
    map->fieldCount = count;
    return true;
}

static bool listFields(Loader* loader, GameMap* map) {
    if (!mapListFields(map)) {
        return loaderFail(loader, "map: the fields do not fit in memory");
    }
    if (map->fieldCount > MAP_MAX_RESOURCE_CELLS) {
        return loaderFail(loader, "map: at most %d cells may hold resources",
                          MAP_MAX_RESOURCE_CELLS);
    }
    return true;
}

/* Reads the optional resource layer, which has the same rows as the cell layer. */
static bool readResources(Loader* loader, const GameDefinitions* definitions, GameMap* map) {
    if (!scriptHasField(loader->script, "resources")) {
        return true;
    }
    if (!loaderOpenTable(loader, "map", "resources")) {
        return false;
    }
    bool valid = loaderOpenTable(loader, "map resources", "legend");
    if (valid) {
        scriptClose(loader->script);
        valid = loaderOpenTable(loader, "map resources", "rows");
    }
    if (valid) {
        uint32_t rowCount = scriptLength(loader->script);
        scriptClose(loader->script);
        if (rowCount != map->height) {
            valid = loaderFail(loader, "map resources: rows must list %u rows", map->height);
        }
    }
    uint32_t cellCount = 0;
    for (uint32_t position = 1; position <= map->height && valid; position++) {
        valid = readResourceRow(loader, definitions, map, position, &cellCount);
    }
    scriptClose(loader->script);
    return valid;
}

static bool readTerrain(Loader* loader, const GameDefinitions* definitions, GameMap* map) {
    if (!loaderOpenTable(loader, "map", "terrain")) {
        return false;
    }
    bool valid = loaderOpenTable(loader, "map terrain", "legend");
    if (valid) {
        scriptClose(loader->script);
        valid = loaderOpenTable(loader, "map terrain", "rows");
    }
    if (valid) {
        uint32_t rowCount = scriptLength(loader->script);
        scriptClose(loader->script);
        if (rowCount != map->height) {
            valid = loaderFail(loader, "map terrain: rows must list %u rows", map->height);
        }
    }
    int32_t cache[256];
    for (size_t index = 0; index < 256; index++) {
        cache[index] = UNRESOLVED;
    }
    for (uint32_t position = 1; position <= map->height && valid; position++) {
        valid = readRow(loader, definitions, map, cache, position);
    }
    scriptClose(loader->script);
    return valid;
}

/*
 * Converts degrees, counted from east toward north, into an angle, rounded
 * to the nearest step, so the degrees that the map editor writes for an
 * angle come back as the same angle.
 */
static Angle angleFromDegrees(Fixed degrees) {
    int64_t scaled = (int64_t)degrees * STEPS_PER_TURN;
    int64_t divisor = (int64_t)DEGREES_PER_TURN * FIXED_ONE;
    int64_t steps = (scaled + (scaled >= 0 ? divisor / 2 : -divisor / 2)) / divisor;
    return (Angle)(uint16_t)(steps % STEPS_PER_TURN + STEPS_PER_TURN);
}

static bool placeIsInside(const GameMap* map, const EntityDefinition* type, Fixed x, Fixed y) {
    Fixed halfWidth = 0;
    Fixed halfHeight = 0;
    if (type->components & COMPONENT_BUILDING) {
        halfWidth = fixedFromRatio(type->building.width, 2);
        halfHeight = fixedFromRatio(type->building.height, 2);
    }
    return x - halfWidth >= 0 && y - halfHeight >= 0 &&
           x + halfWidth <= fixedFromInt((int32_t)map->width) &&
           y + halfHeight <= fixedFromInt((int32_t)map->height);
}

static bool readUnit(Loader* loader, const GameDefinitions* definitions, GameMap* map,
                     const char* place, MapUnit* unit) {
    int64_t player = 0;
    char typeName[DEFINITIONS_NAME_CAPACITY];
    Fixed facing = 0;
    if (!loaderInteger(loader, place, "player", 1, map->playerCount, &player) ||
        !loaderText(loader, place, "type", typeName, sizeof typeName) ||
        !loaderNumber(loader, place, "x", &unit->x) ||
        !loaderNumber(loader, place, "y", &unit->y) ||
        !loaderNumber(loader, place, "facing", &facing)) {
        return false;
    }
    int32_t type = definitionsFindEntityType(definitions, typeName);
    if (type < 0) {
        return loaderFail(loader, "%s: the entity type %s does not exist", place, typeName);
    }
    if (!placeIsInside(map, &definitions->entityTypes[type], unit->x, unit->y)) {
        return loaderFail(loader, "%s: the %s does not fit inside the map", place, typeName);
    }
    unit->player = (uint8_t)(player - 1);
    unit->entityType = (uint16_t)type;
    unit->facing = angleFromDegrees(facing);
    return true;
}

static bool readUnits(Loader* loader, const GameDefinitions* definitions, GameMap* map) {
    if (!loaderOpenTable(loader, "map", "units")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count <= MAP_MAX_START_UNITS;
    if (!valid) {
        loaderFail(loader, "map: units must list at most %d units", MAP_MAX_START_UNITS);
    }
    for (uint32_t position = 1; position <= count && valid; position++) {
        char place[PLACE_CAPACITY];
        snprintf(place, sizeof place, "map unit %u", position);
        valid = scriptOpenElement(loader->script, position);
        if (!valid) {
            loaderFail(loader, "%s must be a table", place);
            break;
        }
        valid = readUnit(loader, definitions, map, place, &map->units[position - 1]);
        scriptClose(loader->script);
    }
    map->unitCount = count;
    scriptClose(loader->script);
    return valid;
}

/* The weights of a cell are either two by two or four by four, as terrain.md allows. */
static bool readWeightsPerCell(Loader* loader, GameMap* map) {
    int64_t weightsPerCell = 0;
    if (!loaderInteger(loader, "map", "weightsPerCell", 2, 4, &weightsPerCell)) {
        return false;
    }
    if (weightsPerCell == 3) {
        return loaderFail(loader, "map: weightsPerCell must be 2 or 4");
    }
    map->weightsPerCell = (uint32_t)weightsPerCell;
    return true;
}

/* The whole numbers of an area, in the order of MapArea. */
static const char* const AREA_KEYS[4] = {"x", "y", "width", "height"};

static bool readArea(Loader* loader, const GameMap* map, const char* place, MapArea* area) {
    int64_t values[4] = {0};
    *area = (MapArea){0};
    bool valid = loaderText(loader, place, "name", area->name, sizeof area->name);
    for (uint32_t key = 0; key < 4 && valid; key++) {
        valid = loaderInteger(loader, place, AREA_KEYS[key], key < 2 ? 0 : 1, MAP_MAX_EDGE,
                              &values[key]);
    }
    if (!valid) {
        return false;
    }
    if (values[0] + values[2] > map->width || values[1] + values[3] > map->height) {
        return loaderFail(loader, "%s: the area does not fit inside the map", place);
    }
    area->x = (int32_t)values[0];
    area->y = (int32_t)values[1];
    area->width = (int32_t)values[2];
    area->height = (int32_t)values[3];
    return true;
}

/* Reads the optional named areas, whose names must differ. */
static bool readAreas(Loader* loader, GameMap* map) {
    if (!scriptHasField(loader->script, "areas")) {
        return true;
    }
    if (!loaderOpenTable(loader, "map", "areas")) {
        return false;
    }
    uint32_t count = scriptLength(loader->script);
    bool valid = count <= MAP_MAX_AREAS ||
                 loaderFail(loader, "map: areas must list at most %d areas", MAP_MAX_AREAS);
    for (uint32_t position = 1; position <= count && valid; position++) {
        char place[PLACE_CAPACITY];
        snprintf(place, sizeof place, "map area %u", position);
        valid = scriptOpenElement(loader->script, position) ||
                loaderFail(loader, "%s must be a table", place);
        if (!valid) {
            break;
        }
        valid = readArea(loader, map, place, &map->areas[position - 1]);
        scriptClose(loader->script);
        for (uint32_t earlier = 0; valid && earlier + 1 < position; earlier++) {
            if (strcmp(map->areas[earlier].name, map->areas[position - 1].name) == 0) {
                valid = loaderFail(loader, "%s: another area has the name %s", place,
                                   map->areas[earlier].name);
            }
        }
    }
    map->areaCount = valid ? count : 0;
    scriptClose(loader->script);
    return valid;
}

bool mapCreateEmpty(GameMap* map, uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || width > MAP_MAX_EDGE || height > MAP_MAX_EDGE) {
        return false;
    }
    map->width = width;
    map->height = height;
    map->terrain = calloc((size_t)width * (size_t)height, 1);
    map->cornerHeights = calloc(((size_t)width + 1) * ((size_t)height + 1), sizeof(Fixed));
    map->resourceTypes = calloc((size_t)width * (size_t)height, 1);
    map->resourceAmounts = calloc((size_t)width * (size_t)height, sizeof(uint16_t));
    bool created = map->terrain != NULL && map->cornerHeights != NULL &&
                   map->resourceTypes != NULL && map->resourceAmounts != NULL && mapListFields(map);
    if (!created) {
        mapRelease(map);
    }
    return created;
}

/*
 * Reads the width and the height of the map. A size beyond the largest
 * that the engine supports gets a reason of its own, which names the
 * limit, rather than the reason of any number out of range.
 */
static bool readSize(Loader* loader, int64_t* width, int64_t* height) {
    if (!loaderInteger(loader, "map", "width", 1, INT32_MAX, width) ||
        !loaderInteger(loader, "map", "height", 1, INT32_MAX, height)) {
        return false;
    }
    if (*width > MAP_MAX_EDGE || *height > MAP_MAX_EDGE) {
        return loaderFail(loader,
                          "map: a map has at most %d cells along each edge, but this one has "
                          "%lld by %lld",
                          MAP_MAX_EDGE, (long long)*width, (long long)*height);
    }
    return true;
}

bool mapReadDescription(Loader* loader, const GameDefinitions* definitions, GameMap* map) {
    int64_t width = 0;
    int64_t height = 0;
    bool valid = loaderText(loader, "map", "title", map->title, sizeof map->title) &&
                 loaderOptionalText(loader, "map", "mission", map->mission, sizeof map->mission) &&
                 readSize(loader, &width, &height) &&
                 loaderText(loader, "map", "terrainSet", map->terrainSet, sizeof map->terrainSet) &&
                 readWeightsPerCell(loader, map);
    if (valid && !mapCreateEmpty(map, (uint32_t)width, (uint32_t)height)) {
        valid = loaderFail(loader, "map: the cells do not fit in memory");
    }
    return valid && readPlayers(loader, map) && readUnits(loader, definitions, map) &&
           readAreas(loader, map);
}

/* Reads a map folder's map.lua, whose cell and resource layers are text rows. */
static bool readMap(Loader* loader, const GameDefinitions* definitions, GameMap* map) {
    if (!loaderOpenGlobal(loader, "map")) {
        return false;
    }
    bool valid = mapReadDescription(loader, definitions, map) &&
                 readTerrain(loader, definitions, map) && readResources(loader, definitions, map) &&
                 listFields(loader, map);
    scriptClose(loader->script);
    return valid;
}

bool mapLoad(const char* gameFolder, const char* mapName, const GameDefinitions* definitions,
             GameMap* map, char* error, size_t errorCapacity) {
    *map = (GameMap){0};
    /* A map that a mod brings is found in the mod's folder. */
    gameFolder = modsMapSource(definitions->mods, gameFolder, mapName);
    char packagePath[PATH_CAPACITY];
    snprintf(packagePath, sizeof packagePath, "%s/maps/%s.phx", gameFolder, mapName);
    if (mapPackageExists(packagePath)) {
        return mapPackageLoad(packagePath, definitions, map, error, errorCapacity);
    }
    char folder[PATH_CAPACITY];
    snprintf(folder, sizeof folder, "%s/maps/%s", gameFolder, mapName);
    return mapLoadFolder(folder, definitions, map, error, errorCapacity);
}

bool mapLoadFolder(const char* folder, const GameDefinitions* definitions, GameMap* map,
                   char* error, size_t errorCapacity) {
    *map = (GameMap){0};
    Loader loader;
    bool loaded = loaderBegin(&loader, error, errorCapacity) &&
                  loaderRun(&loader, folder, "map.lua") && readMap(&loader, definitions, map);
    loaderEnd(&loader);
    if (!loaded) {
        mapRelease(map);
    }
    return loaded;
}

/* Reads a whole text file into memory that the caller frees, or returns NULL. */
static char* readTextFile(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return NULL;
    }
    long length = -1;
    if (fseek(file, 0, SEEK_END) == 0) {
        length = ftell(file);
    }
    char* text = NULL;
    if (length >= 0 && fseek(file, 0, SEEK_SET) == 0) {
        text = calloc((size_t)length + 1, 1);
    }
    if (text != NULL && fread(text, 1, (size_t)length, file) != (size_t)length) {
        free(text);
        text = NULL;
    }
    fclose(file);
    return text;
}

char* mapReadFile(const char* gameFolder, const char* mapName, const char* fileName) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/maps/%s.phx", gameFolder, mapName);
    if (mapPackageExists(path)) {
        return mapPackageReadFile(path, fileName);
    }
    snprintf(path, sizeof path, "%s/maps/%s", gameFolder, mapName);
    return mapReadFolderFile(path, fileName);
}

char* mapReadFolderFile(const char* folder, const char* fileName) {
    char path[PATH_CAPACITY];
    snprintf(path, sizeof path, "%s/%s", folder, fileName);
    return readTextFile(path);
}

int32_t mapKindOf(char (*kinds)[DEFINITIONS_NAME_CAPACITY], uint32_t* kindCount, const char* name) {
    for (uint32_t kind = 0; kind < *kindCount; kind++) {
        if (strcmp(kinds[kind], name) == 0) {
            return (int32_t)kind;
        }
    }
    if (*kindCount == MAP_MAX_LOOK_KINDS || strlen(name) >= DEFINITIONS_NAME_CAPACITY) {
        return -1;
    }
    snprintf(kinds[*kindCount], DEFINITIONS_NAME_CAPACITY, "%s", name);
    return (int32_t)(*kindCount)++;
}

void mapRelease(GameMap* map) {
    free(map->weights);
    map->weights = NULL;
    map->weightLayers = 0;
    free(map->terrain);
    free(map->cornerHeights);
    free(map->resourceTypes);
    free(map->resourceAmounts);
    free(map->fieldCells);
    map->fieldCells = NULL;
    map->fieldCount = 0;
    map->terrain = NULL;
    map->cornerHeights = NULL;
    map->resourceTypes = NULL;
    map->resourceAmounts = NULL;
}

int32_t mapFieldOfCell(const GameMap* map, uint32_t cell) {
    uint32_t low = 0;
    uint32_t high = map->fieldCount;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (map->fieldCells[middle] < cell) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return low < map->fieldCount && map->fieldCells[low] == cell ? (int32_t)low : -1;
}

uint64_t mapHash(const GameMap* map) {
    StateHash hash = stateHashBegin();
    stateHashUint32(&hash, map->width);
    stateHashUint32(&hash, map->height);
    stateHashUint32(&hash, map->playerCount);
    stateHashBytes(&hash, map->terrain, (size_t)map->width * map->height);
    size_t cornerCount = ((size_t)map->width + 1) * ((size_t)map->height + 1);
    for (size_t corner = 0; corner < cornerCount; corner++) {
        stateHashUint32(&hash, (uint32_t)map->cornerHeights[corner]);
    }
    stateHashBytes(&hash, map->resourceTypes, (size_t)map->width * map->height);
    for (size_t cell = 0; cell < (size_t)map->width * map->height; cell++) {
        stateHashUint32(&hash, map->resourceAmounts[cell]);
    }
    stateHashUint32(&hash, map->unitCount);
    for (uint32_t index = 0; index < map->unitCount; index++) {
        const MapUnit* unit = &map->units[index];
        stateHashUint32(&hash, unit->player);
        stateHashUint32(&hash, unit->entityType);
        stateHashUint32(&hash, (uint32_t)unit->x);
        stateHashUint32(&hash, (uint32_t)unit->y);
        stateHashUint32(&hash, unit->facing);
    }
    return hash.value;
}

TerrainCells mapTerrainCells(const GameMap* map) {
    return (TerrainCells){
        .width = map->width,
        .height = map->height,
        .classes = map->terrain,
        .weightsPerCell = map->weightsPerCell,
        .paintedWeights = map->weights,
        .paintedLayers = map->weightLayers,
    };
}
