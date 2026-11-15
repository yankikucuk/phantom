#include "strategy/data/mapPackage.h"

#include "engine/core/byteStream.h"
#include "engine/data/loader.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapDescription.h"

#include <miniz.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * terrain.bin holds the cells of a map. All numbers are little-endian.
 *
 *   header     "PHTB", format version (u32), width and height in cells,
 *              weights per cell and the number of weight layers (u32 each)
 *   sections   each a tag (4 bytes), its size (u64) and its bytes:
 *     CLAS     the names of the terrain classes that LOGI numbers: count
 *              (u32) and the texts
 *     LOGI     the terrain class of every cell (u8), rows from the south
 *     RTYP     the names of the resources that RESO numbers, like CLAS
 *     RESO     the cells that hold resources: count (u32) and, for each,
 *              its cell (u32), resource (u8) and amount (u16)
 *     HEIG     the height of every corner of every cell (i32, Q16.16)
 *     WEIG     the painted material weights, layer after layer, four bytes
 *              per sample, as terrainWeights.h lays them out
 *     DECA     the decals, only when the map has some: the names of their
 *              kinds like CLAS, then the count (u32) and, for each decal in
 *              drawing order, its kind (u8), x and y (i32, Q16.16), angle
 *              (u16, steps of a whole turn of 65536) and scale (i32, Q16.16)
 *     PROP     the props, only when the map has some, laid out as DECA with
 *              the facing in place of the angle
 *     ROAD     the roads, only when the map has some, from the second
 *              version on: the names of their kinds like CLAS, then the
 *              count (u32) and, for each road in drawing order, its kind
 *              (u8), scale (i32, Q16.16), the number of its points (u32, at
 *              least two) and each point's x and y (i32, Q16.16)
 *
 * Classes and resources are stored by name and matched to the definitions
 * when the map loads, so a map survives definitions that list them in
 * another order. A reader skips sections it does not know, so later
 * versions can add sections that older engines ignore. The second version
 * added ROAD; files of the first version read as before.
 */

enum {
    FORMAT_VERSION = 2,
    PATH_CAPACITY = 1100,
    TEXT_CAPACITY = 512,
    DEGREES_PER_TURN = 360,
    STEPS_PER_TURN = 65536,
    /* Decimals are written with six digits, enough for a step of Q16.16 to survive. */
    DECIMAL_SCALE = 1000000,
};

static const char MAGIC[4] = {'P', 'H', 'T', 'B'};

static bool fail(char* error, size_t errorCapacity, const char* path, const char* message) {
    snprintf(error, errorCapacity, "%s: %s", path, message);
    return false;
}

bool mapPackageExists(const char* path) {
    FILE* file = fopen(path, "rb");
    if (file != NULL) {
        fclose(file);
    }
    return file != NULL;
}

/* Appends formatted text. */
static void appendText(ByteWriter* writer, const char* format, ...) {
    char text[TEXT_CAPACITY];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(text, sizeof text, format, arguments);
    va_end(arguments);
    if (length < 0 || (size_t)length >= sizeof text) {
        writer->failed = true;
        return;
    }
    byteWrite(writer, text, (size_t)length);
}

/* Appends a text as a Lua string, escaping what Lua would read otherwise. */
static void appendString(ByteWriter* writer, const char* text) {
    byteWrite(writer, "\"", 1);
    for (const char* letter = text; *letter != '\0'; letter++) {
        if (*letter == '"' || *letter == '\\') {
            byteWrite(writer, "\\", 1);
            byteWrite(writer, letter, 1);
        } else if (*letter == '\n') {
            byteWrite(writer, "\\n", 2);
        } else {
            byteWrite(writer, letter, 1);
        }
    }
    byteWrite(writer, "\"", 1);
}

/*
 * Appends a non-negative ratio of whole numbers as a decimal with up to six
 * digits after the point, without trailing zeros, rounded to the nearest.
 */
static void appendDecimal(ByteWriter* writer, uint64_t numerator, uint64_t denominator) {
    uint64_t scaled = (numerator * DECIMAL_SCALE + denominator / 2) / denominator;
    uint64_t whole = scaled / DECIMAL_SCALE;
    uint64_t fraction = scaled % DECIMAL_SCALE;
    if (fraction == 0) {
        appendText(writer, "%llu", (unsigned long long)whole);
        return;
    }
    char digits[8];
    snprintf(digits, sizeof digits, "%06llu", (unsigned long long)fraction);
    for (size_t last = strlen(digits); last > 0 && digits[last - 1] == '0'; last--) {
        digits[last - 1] = '\0';
    }
    appendText(writer, "%llu.%s", (unsigned long long)whole, digits);
}

static void appendFixed(ByteWriter* writer, Fixed value) {
    if (value < 0) {
        byteWrite(writer, "-", 1);
        value = -value;
    }
    appendDecimal(writer, (uint64_t)value, FIXED_ONE);
}

static void describePlayers(ByteWriter* writer, const GameMap* map) {
    appendText(writer, "    players = {\n");
    for (uint32_t number = 0; number < map->playerCount; number++) {
        const MapPlayer* player = &map->players[number];
        appendText(writer, "        { name = ");
        appendString(writer, player->name);
        appendText(writer, ", color = { %u, %u, %u } },\n", player->red, player->green,
                   player->blue);
    }
    appendText(writer, "    },\n");
}

static void describeUnits(ByteWriter* writer, const GameMap* map,
                          const GameDefinitions* definitions) {
    appendText(writer, "    units = {\n");
    for (uint32_t number = 0; number < map->unitCount; number++) {
        const MapUnit* unit = &map->units[number];
        appendText(writer, "        { player = %u, type = ", unit->player + 1);
        appendString(writer, definitions->entityTypes[unit->entityType].name);
        appendText(writer, ", x = ");
        appendFixed(writer, unit->x);
        appendText(writer, ", y = ");
        appendFixed(writer, unit->y);
        appendText(writer, ", facing = ");
        appendDecimal(writer, (uint64_t)unit->facing * DEGREES_PER_TURN, STEPS_PER_TURN);
        appendText(writer, " },\n");
    }
    appendText(writer, "    },\n");
}

static void describeAreas(ByteWriter* writer, const GameMap* map) {
    appendText(writer, "    areas = {\n");
    for (uint32_t number = 0; number < map->areaCount; number++) {
        const MapArea* area = &map->areas[number];
        appendText(writer, "        { name = ");
        appendString(writer, area->name);
        appendText(writer, ", x = %d, y = %d, width = %d, height = %d },\n", area->x, area->y,
                   area->width, area->height);
    }
    appendText(writer, "    },\n");
}

char* mapPackageDescribe(const GameMap* map, const GameDefinitions* definitions) {
    ByteWriter writer = {0};
    appendText(&writer, "-- The description of a map, written by the map editor of Phantom.\n"
                        "-- Its cells lie in terrain.bin beside this file.\n"
                        "map = {\n    title = ");
    appendString(&writer, map->title);
    if (map->mission[0] != '\0') {
        appendText(&writer, ",\n    mission = ");
        appendString(&writer, map->mission);
    }
    appendText(&writer, ",\n    width = %u,\n    height = %u,\n    terrainSet = ", map->width,
               map->height);
    appendString(&writer, map->terrainSet);
    appendText(&writer, ",\n    weightsPerCell = %u,\n", map->weightsPerCell);
    describePlayers(&writer, map);
    describeUnits(&writer, map, definitions);
    describeAreas(&writer, map);
    appendText(&writer, "}\n");
    byteWrite(&writer, "", 1);
    if (writer.failed) {
        byteWriterRelease(&writer);
        return NULL;
    }
    return (char*)writer.bytes;
}

static void beginSection(ByteWriter* writer, const char tag[4], size_t size) {
    byteWrite(writer, tag, 4);
    byteWriteNumber(writer, size, 8);
}

/* Writes a section of names, so the numbers of another section can be matched by name. */
static void writeNames(ByteWriter* writer, const char tag[4], const char* names, size_t stride,
                       uint32_t count) {
    ByteWriter section = {0};
    byteWriteNumber(&section, count, 4);
    for (uint32_t number = 0; number < count; number++) {
        byteWriteText(&section, names + number * stride);
    }
    beginSection(writer, tag, section.size);
    byteWrite(writer, section.bytes, section.size);
    writer->failed |= section.failed;
    byteWriterRelease(&section);
}

/* Writes a section of decals or props: the names of their kinds, then each one. */
static void writeLooks(ByteWriter* writer, const char tag[4],
                       const char (*kinds)[DEFINITIONS_NAME_CAPACITY], uint32_t kindCount,
                       const MapLook* looks, uint32_t count) {
    ByteWriter section = {0};
    byteWriteNumber(&section, kindCount, 4);
    for (uint32_t kind = 0; kind < kindCount; kind++) {
        byteWriteText(&section, kinds[kind]);
    }
    byteWriteNumber(&section, count, 4);
    for (uint32_t number = 0; number < count; number++) {
        const MapLook* look = &looks[number];
        byteWriteNumber(&section, look->kind, 1);
        byteWriteNumber(&section, (uint32_t)look->x, 4);
        byteWriteNumber(&section, (uint32_t)look->y, 4);
        byteWriteNumber(&section, look->angle, 2);
        byteWriteNumber(&section, (uint32_t)look->scale, 4);
    }
    beginSection(writer, tag, section.size);
    byteWrite(writer, section.bytes, section.size);
    writer->failed |= section.failed;
    byteWriterRelease(&section);
}

/* Writes the section of roads: the names of their kinds, then each road with its points. */
static void writeRoads(ByteWriter* writer, const GameMap* map) {
    ByteWriter section = {0};
    byteWriteNumber(&section, map->roadKindCount, 4);
    for (uint32_t kind = 0; kind < map->roadKindCount; kind++) {
        byteWriteText(&section, map->roadKinds[kind]);
    }
    byteWriteNumber(&section, map->roadCount, 4);
    for (uint32_t number = 0; number < map->roadCount; number++) {
        const MapRoad* road = &map->roads[number];
        byteWriteNumber(&section, road->kind, 1);
        byteWriteNumber(&section, (uint32_t)road->scale, 4);
        byteWriteNumber(&section, road->pointCount, 4);
        for (uint32_t point = 0; point < road->pointCount; point++) {
            const MapPoint* place = &map->roadPoints[road->firstPoint + point];
            byteWriteNumber(&section, (uint32_t)place->x, 4);
            byteWriteNumber(&section, (uint32_t)place->y, 4);
        }
    }
    beginSection(writer, "ROAD", section.size);
    byteWrite(writer, section.bytes, section.size);
    writer->failed |= section.failed;
    byteWriterRelease(&section);
}

static size_t weightBytes(const GameMap* map) {
    size_t samples = (size_t)map->width * map->weightsPerCell * map->height * map->weightsPerCell;
    return samples * 4 * map->weightLayers;
}

static void encodeTerrain(const GameMap* map, const GameDefinitions* definitions,
                          ByteWriter* writer) {
    size_t cellCount = (size_t)map->width * map->height;
    byteWrite(writer, MAGIC, sizeof MAGIC);
    byteWriteNumber(writer, FORMAT_VERSION, 4);
    byteWriteNumber(writer, map->width, 4);
    byteWriteNumber(writer, map->height, 4);
    byteWriteNumber(writer, map->weightsPerCell, 4);
    byteWriteNumber(writer, map->weights != NULL ? map->weightLayers : 0, 4);
    writeNames(writer, "CLAS", definitions->terrainClasses[0].name, sizeof(TerrainClass),
               definitions->terrainClassCount);
    beginSection(writer, "LOGI", cellCount);
    byteWrite(writer, map->terrain, cellCount);
    writeNames(writer, "RTYP", definitions->resources[0].name, sizeof(ResourceType),
               definitions->resourceCount);
    beginSection(writer, "RESO", 4 + (size_t)map->fieldCount * 7);
    byteWriteNumber(writer, map->fieldCount, 4);
    for (uint32_t field = 0; field < map->fieldCount; field++) {
        uint32_t cell = map->fieldCells[field];
        byteWriteNumber(writer, cell, 4);
        byteWriteNumber(writer, map->resourceTypes[cell], 1);
        byteWriteNumber(writer, map->resourceAmounts[cell], 2);
    }
    size_t cornerCount = ((size_t)map->width + 1) * ((size_t)map->height + 1);
    beginSection(writer, "HEIG", cornerCount * 4);
    for (size_t corner = 0; corner < cornerCount; corner++) {
        byteWriteNumber(writer, (uint32_t)map->cornerHeights[corner], 4);
    }
    if (map->weights != NULL) {
        beginSection(writer, "WEIG", weightBytes(map));
        byteWrite(writer, map->weights, weightBytes(map));
    }
    if (map->decalCount > 0) {
        writeLooks(writer, "DECA", map->decalKinds, map->decalKindCount, map->decals,
                   map->decalCount);
    }
    if (map->propCount > 0) {
        writeLooks(writer, "PROP", map->propKinds, map->propKindCount, map->props, map->propCount);
    }
    if (map->roadCount > 0) {
        writeRoads(writer, map);
    }
}

static bool replaceFile(const char* temporaryPath, const char* path) {
#ifdef _WIN32
    remove(path);
#endif
    return rename(temporaryPath, path) == 0;
}

static bool addEntry(mz_zip_archive* zip, const char* name, const void* bytes, size_t size) {
    return mz_zip_writer_add_mem(zip, name, bytes, size, MZ_BEST_COMPRESSION) != 0;
}

bool mapPackageWrite(const char* path, const GameMap* map, const GameDefinitions* definitions,
                     const char* missionText, char* error, size_t errorCapacity) {
    char* description = mapPackageDescribe(map, definitions);
    ByteWriter terrain = {0};
    encodeTerrain(map, definitions, &terrain);
    char temporaryPath[PATH_CAPACITY];
    snprintf(temporaryPath, sizeof temporaryPath, "%s.part", path);
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    bool written =
        description != NULL && !terrain.failed && mz_zip_writer_init_file(&zip, temporaryPath, 0);
    bool opened = written;
    written =
        written && addEntry(&zip, "map.lua", description, strlen(description)) &&
        addEntry(&zip, "terrain.bin", terrain.bytes, terrain.size) &&
        (missionText == NULL || addEntry(&zip, "mission.lua", missionText, strlen(missionText))) &&
        mz_zip_writer_finalize_archive(&zip);
    if (opened) {
        written &= mz_zip_writer_end(&zip) != 0;
    }
    free(description);
    byteWriterRelease(&terrain);
    if (!written || !replaceFile(temporaryPath, path)) {
        remove(temporaryPath);
        return fail(error, errorCapacity, path, "the map package cannot be written");
    }
    return true;
}

/* Reads a file of an open package into memory that ends with a zero byte, or returns NULL. */
static char* extract(mz_zip_archive* zip, const char* name, size_t* size) {
    size_t length = 0;
    char* bytes = mz_zip_reader_extract_file_to_heap(zip, name, &length, 0);
    if (bytes == NULL) {
        return NULL;
    }
    char* text = malloc(length + 1);
    if (text != NULL) {
        memcpy(text, bytes, length);
        text[length] = '\0';
    }
    mz_free(bytes);
    *size = text != NULL ? length : 0;
    return text;
}

char* mapPackageReadFile(const char* path, const char* fileName) {
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_reader_init_file(&zip, path, 0)) {
        return NULL;
    }
    size_t size = 0;
    char* text = extract(&zip, fileName, &size);
    mz_zip_reader_end(&zip);
    return text;
}

/* Reads a section of names and matches each to its number in the definitions, or -1. */
static bool readNames(ByteReader* reader, const GameDefinitions* definitions, bool classes,
                      int32_t* numbers, uint32_t capacity, uint32_t* count) {
    uint64_t total = byteReadNumber(reader, 4);
    if (reader->broken || total > capacity) {
        return false;
    }
    *count = (uint32_t)total;
    for (uint32_t number = 0; number < *count; number++) {
        char name[DEFINITIONS_NAME_CAPACITY];
        byteReadText(reader, name, sizeof name);
        numbers[number] = -1;
        uint32_t known = classes ? definitions->terrainClassCount : definitions->resourceCount;
        for (uint32_t index = 0; index < known; index++) {
            const char* candidate = classes ? definitions->terrainClasses[index].name
                                            : definitions->resources[index].name;
            if (strcmp(candidate, name) == 0) {
                numbers[number] = (int32_t)index;
            }
        }
    }
    return !reader->broken;
}

/* The numbers of the classes and the resources in the file, matched to the definitions. */
typedef struct NameMatches {
    int32_t classes[256];
    uint32_t classCount;
    int32_t resources[256];
    uint32_t resourceCount;
} NameMatches;

static bool readLogic(ByteReader* reader, const NameMatches* matches, GameMap* map) {
    size_t cellCount = (size_t)map->width * map->height;
    const uint8_t* bytes = byteRead(reader, cellCount);
    for (size_t cell = 0; bytes != NULL && cell < cellCount; cell++) {
        if (bytes[cell] >= matches->classCount || matches->classes[bytes[cell]] < 0) {
            return false;
        }
        map->terrain[cell] = (uint8_t)matches->classes[bytes[cell]];
    }
    return bytes != NULL;
}

static bool readResources(ByteReader* reader, const NameMatches* matches, GameMap* map) {
    uint64_t count = byteReadNumber(reader, 4);
    if (reader->broken || count > MAP_MAX_RESOURCE_CELLS) {
        return false;
    }
    for (uint32_t field = 0; field < count; field++) {
        uint64_t cell = byteReadNumber(reader, 4);
        uint64_t type = byteReadNumber(reader, 1);
        uint64_t amount = byteReadNumber(reader, 2);
        if (reader->broken || cell >= (uint64_t)map->width * map->height ||
            type >= matches->resourceCount || matches->resources[type] < 0 || amount == 0) {
            return false;
        }
        map->resourceTypes[cell] = (uint8_t)matches->resources[type];
        map->resourceAmounts[cell] = (uint16_t)amount;
    }
    return mapListFields(map);
}

static bool readHeights(ByteReader* reader, GameMap* map) {
    size_t cornerCount = ((size_t)map->width + 1) * ((size_t)map->height + 1);
    for (size_t corner = 0; corner < cornerCount; corner++) {
        map->cornerHeights[corner] = (Fixed)byteReadNumber(reader, 4);
    }
    return !reader->broken;
}

static bool readWeights(ByteReader* reader, GameMap* map, uint32_t layers) {
    map->weightLayers = layers;
    size_t size = weightBytes(map);
    const uint8_t* bytes = byteRead(reader, size);
    map->weights = bytes != NULL && size > 0 ? malloc(size) : NULL;
    if (map->weights == NULL) {
        map->weightLayers = 0;
        return false;
    }
    memcpy(map->weights, bytes, size);
    return true;
}

/* Reads a section of decals or props, refusing kinds the section does not name. */
static bool readLooks(ByteReader* reader, char (*kinds)[DEFINITIONS_NAME_CAPACITY],
                      uint32_t* kindCount, MapLook* looks, uint32_t* count, uint32_t capacity) {
    uint64_t names = byteReadNumber(reader, 4);
    if (reader->broken || names > MAP_MAX_LOOK_KINDS) {
        return false;
    }
    for (uint32_t kind = 0; kind < names; kind++) {
        byteReadText(reader, kinds[kind], DEFINITIONS_NAME_CAPACITY);
    }
    *kindCount = (uint32_t)names;
    uint64_t total = byteReadNumber(reader, 4);
    if (reader->broken || total > capacity) {
        return false;
    }
    for (uint32_t number = 0; number < total; number++) {
        MapLook* look = &looks[number];
        uint64_t kind = byteReadNumber(reader, 1);
        look->x = (Fixed)byteReadNumber(reader, 4);
        look->y = (Fixed)byteReadNumber(reader, 4);
        look->angle = (Angle)byteReadNumber(reader, 2);
        look->scale = (Fixed)byteReadNumber(reader, 4);
        if (reader->broken || kind >= names || look->scale <= 0) {
            return false;
        }
        look->kind = (uint8_t)kind;
    }
    *count = (uint32_t)total;
    return true;
}

/* Reads the points of one road, appending them to the map's list of road points. */
static bool readRoadPoints(ByteReader* reader, GameMap* map, MapRoad* road) {
    uint64_t count = byteReadNumber(reader, 4);
    if (reader->broken || count < 2 || count > MAP_MAX_ROAD_POINTS - map->roadPointCount) {
        return false;
    }
    road->firstPoint = map->roadPointCount;
    road->pointCount = (uint32_t)count;
    for (uint32_t point = 0; point < count; point++) {
        MapPoint* place = &map->roadPoints[map->roadPointCount++];
        place->x = (Fixed)byteReadNumber(reader, 4);
        place->y = (Fixed)byteReadNumber(reader, 4);
    }
    return !reader->broken;
}

/* Reads the section of roads, refusing kinds the section does not name. */
static bool readRoads(ByteReader* reader, GameMap* map) {
    uint64_t names = byteReadNumber(reader, 4);
    if (reader->broken || names > MAP_MAX_LOOK_KINDS) {
        return false;
    }
    for (uint32_t kind = 0; kind < names; kind++) {
        byteReadText(reader, map->roadKinds[kind], DEFINITIONS_NAME_CAPACITY);
    }
    map->roadKindCount = (uint32_t)names;
    uint64_t total = byteReadNumber(reader, 4);
    if (reader->broken || total > MAP_MAX_ROADS) {
        return false;
    }
    map->roadCount = 0;
    map->roadPointCount = 0;
    for (uint32_t number = 0; number < total; number++) {
        MapRoad* road = &map->roads[number];
        uint64_t kind = byteReadNumber(reader, 1);
        road->scale = (Fixed)byteReadNumber(reader, 4);
        if (reader->broken || kind >= names || road->scale <= 0 ||
            !readRoadPoints(reader, map, road)) {
            return false;
        }
        road->kind = (uint8_t)kind;
        map->roadCount = number + 1;
    }
    return true;
}

/* Reads one section of terrain.bin into the map, and skips a section it does not know. */
static bool readSection(ByteReader* reader, const GameDefinitions* definitions,
                        NameMatches* matches, uint32_t layers, GameMap* map) {
    const uint8_t* tag = byteRead(reader, 4);
    uint64_t size = byteReadNumber(reader, 8);
    if (tag == NULL || reader->broken || size > byteReaderRemaining(reader)) {
        return false;
    }
    ByteReader section = byteReaderOf(byteRead(reader, (size_t)size), (size_t)size);
    bool valid = true;
    if (memcmp(tag, "CLAS", 4) == 0) {
        valid = readNames(&section, definitions, true, matches->classes, 256, &matches->classCount);
    } else if (memcmp(tag, "LOGI", 4) == 0) {
        valid = readLogic(&section, matches, map);
    } else if (memcmp(tag, "RTYP", 4) == 0) {
        valid = readNames(&section, definitions, false, matches->resources, 256,
                          &matches->resourceCount);
    } else if (memcmp(tag, "RESO", 4) == 0) {
        valid = readResources(&section, matches, map);
    } else if (memcmp(tag, "HEIG", 4) == 0) {
        valid = readHeights(&section, map);
    } else if (memcmp(tag, "WEIG", 4) == 0) {
        valid = layers > 0 && readWeights(&section, map, layers);
    } else if (memcmp(tag, "DECA", 4) == 0) {
        valid = readLooks(&section, map->decalKinds, &map->decalKindCount, map->decals,
                          &map->decalCount, MAP_MAX_DECALS);
    } else if (memcmp(tag, "PROP", 4) == 0) {
        valid = readLooks(&section, map->propKinds, &map->propKindCount, map->props,
                          &map->propCount, MAP_MAX_PROPS);
    } else if (memcmp(tag, "ROAD", 4) == 0) {
        valid = readRoads(&section, map);
    } else {
        return true;
    }
    return valid && byteReaderRemaining(&section) == 0;
}

/* Reads terrain.bin into a map whose description has already set its size. */
static bool readTerrain(const uint8_t* bytes, size_t size, const GameDefinitions* definitions,
                        GameMap* map) {
    ByteReader reader = byteReaderOf(bytes, size);
    const uint8_t* magic = byteRead(&reader, sizeof MAGIC);
    uint64_t version = byteReadNumber(&reader, 4);
    uint64_t width = byteReadNumber(&reader, 4);
    uint64_t height = byteReadNumber(&reader, 4);
    uint64_t weightsPerCell = byteReadNumber(&reader, 4);
    uint64_t layers = byteReadNumber(&reader, 4);
    if (magic == NULL || memcmp(magic, MAGIC, sizeof MAGIC) != 0 || version < 1 ||
        version > FORMAT_VERSION || width != map->width || height != map->height ||
        weightsPerCell != map->weightsPerCell || layers > 64) {
        return false;
    }
    NameMatches* matches = calloc(1, sizeof *matches);
    bool valid = matches != NULL;
    while (valid && byteReaderRemaining(&reader) > 0) {
        valid = readSection(&reader, definitions, matches, (uint32_t)layers, map);
    }
    free(matches);
    return valid && !reader.broken;
}

static bool loadPackage(mz_zip_archive* zip, const char* path, const GameDefinitions* definitions,
                        GameMap* map, char* error, size_t errorCapacity) {
    size_t size = 0;
    char* description = extract(zip, "map.lua", &size);
    if (description == NULL) {
        return fail(error, errorCapacity, path, "the package holds no map.lua");
    }
    Loader loader;
    char chunkName[PATH_CAPACITY];
    snprintf(chunkName, sizeof chunkName, "@%s/map.lua", path);
    bool loaded = loaderBegin(&loader, error, errorCapacity) &&
                  loaderRunText(&loader, chunkName, description) &&
                  loaderOpenGlobal(&loader, "map") && mapReadDescription(&loader, definitions, map);
    loaderEnd(&loader);
    free(description);
    if (!loaded) {
        return false;
    }
    char* terrain = extract(zip, "terrain.bin", &size);
    loaded = terrain != NULL && readTerrain((const uint8_t*)terrain, size, definitions, map);
    free(terrain);
    return loaded ||
           fail(error, errorCapacity, path,
                "terrain.bin is missing, damaged or names a class or resource the game lacks");
}

bool mapPackageLoad(const char* path, const GameDefinitions* definitions, GameMap* map, char* error,
                    size_t errorCapacity) {
    *map = (GameMap){0};
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_reader_init_file(&zip, path, 0)) {
        return fail(error, errorCapacity, path, "the map package cannot be read");
    }
    bool loaded = loadPackage(&zip, path, definitions, map, error, errorCapacity);
    mz_zip_reader_end(&zip);
    if (!loaded) {
        mapRelease(map);
    }
    return loaded;
}
