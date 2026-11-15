/*
 * Loads and plays a map of the largest size the engine supports, 512 by
 * 512 cells, through the same paths as a game: the test writes the map as
 * a .phx package into a copy of the test game's data, loads it by name
 * and plays a match on it. Fields of ore cover a large share of the map,
 * so the harvesters' search for the nearest field and the snapshots meet
 * many resource cells, and four computer opponents with harvesters and
 * riflemen play from the corners. A game saved halfway goes on exactly
 * like the original, and a map one cell wider is refused with a clear
 * reason, from a folder and from a package. The test prints what the map costs in memory and time.
 *
 * The first argument, when given, caps the cells of ore, which served to
 * measure the engine before larger fields were possible.
 */

#include "check.h"
#include "strategy/data/definitionsLoader.h"
#include "strategy/data/mapPackage.h"
#include "strategy/match/match.h"
#include "strategy/simulation/systems.h"

#include <miniz.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum {
    EDGE = 512,
    PLAYERS = 4,
    /* Every base keeps a square of this many cells free of ore in its corner. */
    BASE_EDGE = 64,
    /* Ore lies in square blocks of this many cells, in a checkerboard of blocks. */
    BLOCK_EDGE = 16,
    ORE_PER_CELL = 400,
    HARVESTERS_PER_PLAYER = 24,
    RIFLEMEN_PER_PLAYER = 80,
    GAME_TICKS = 2400,
    SAVE_TICK = 1200,
    SEARCHING_HARVESTERS = 256,
};

static const char* const GAME = PHANTOM_TEST_OUTPUT "/largestGame";

static uint64_t referenceHashes[GAME_TICKS + 1];

static double secondsNow(void) {
    struct timespec now;
    timespec_get(&now, TIME_UTC);
    return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

static uint16_t typeNamed(const GameDefinitions* definitions, const char* name) {
    int32_t type = definitionsFindEntityType(definitions, name);
    CHECK(type >= 0);
    return (uint16_t)type;
}

/* Adds a starting unit whose middle lies at the point, in cells. */
static void addUnit(GameMap* map, uint8_t player, uint16_t type, Fixed x, Fixed y) {
    CHECK(map->unitCount < MAP_MAX_START_UNITS);
    map->units[map->unitCount++] = (MapUnit){player, type, x, y, 0};
}

/*
 * Lays out a base in the square of the corner: a construction yard, a
 * power plant and two refineries, the harvesters in a row before them and
 * the riflemen in a block beside them.
 */
static void addBase(GameMap* map, const GameDefinitions* definitions, uint8_t player, uint32_t left,
                    uint32_t bottom) {
    Fixed x = fixedFromInt((int32_t)left);
    Fixed y = fixedFromInt((int32_t)bottom);
    addUnit(map, player, typeNamed(definitions, "constructionYard"),
            x + 8 * FIXED_ONE + FIXED_ONE / 2, y + 8 * FIXED_ONE + FIXED_ONE / 2);
    addUnit(map, player, typeNamed(definitions, "powerPlant"), x + 13 * FIXED_ONE,
            y + 8 * FIXED_ONE);
    uint16_t refinery = typeNamed(definitions, "refinery");
    addUnit(map, player, refinery, x + 17 * FIXED_ONE + FIXED_ONE / 2, y + 8 * FIXED_ONE);
    addUnit(map, player, refinery, x + 22 * FIXED_ONE + FIXED_ONE / 2, y + 8 * FIXED_ONE);
    uint16_t harvester = typeNamed(definitions, "harvester");
    for (int32_t number = 0; number < HARVESTERS_PER_PLAYER; number++) {
        addUnit(map, player, harvester, x + (6 + number) * FIXED_ONE + FIXED_ONE / 2,
                y + 13 * FIXED_ONE + FIXED_ONE / 2);
    }
    uint16_t rifleman = typeNamed(definitions, "rifleman");
    for (int32_t number = 0; number < RIFLEMEN_PER_PLAYER; number++) {
        addUnit(map, player, rifleman, x + (34 + number % 10) * FIXED_ONE + FIXED_ONE / 2,
                y + (20 + number / 10) * FIXED_ONE + FIXED_ONE / 2);
    }
}

static bool insideBase(uint32_t x, uint32_t y) {
    bool nearX = x < BASE_EDGE || x >= EDGE - BASE_EDGE;
    bool nearY = y < BASE_EDGE || y >= EDGE - BASE_EDGE;
    return nearX && nearY;
}

/*
 * Puts ore into every other block of the checkerboard outside the bases,
 * taking only every stride-th block when the cells are capped, and returns
 * the cells that hold ore. A ridge of rock with gaps runs across the
 * middle, so the routes have something to go around.
 */
static uint32_t paintMap(GameMap* map, uint32_t cellCap) {
    uint32_t blocksPerEdge = EDGE / BLOCK_EDGE;
    uint32_t candidates = blocksPerEdge * blocksPerEdge / 2;
    uint32_t wanted = cellCap / (BLOCK_EDGE * BLOCK_EDGE);
    uint32_t stride = wanted >= candidates ? 1 : (candidates + wanted - 1) / wanted;
    uint32_t candidate = 0;
    uint32_t cells = 0;
    /* The ridge runs along the middle row, which is why its cells are left out of the count. */
    for (uint32_t blockY = 0; blockY < blocksPerEdge; blockY++) {
        for (uint32_t blockX = (blockY % 2); blockX < blocksPerEdge; blockX += 2) {
            bool taken = candidate++ % stride == 0;
            for (uint32_t y = blockY * BLOCK_EDGE; taken && y < (blockY + 1) * BLOCK_EDGE; y++) {
                for (uint32_t x = blockX * BLOCK_EDGE; x < (blockX + 1) * BLOCK_EDGE; x++) {
                    if (!insideBase(x, y) && cells < cellCap) {
                        map->resourceAmounts[y * EDGE + x] = ORE_PER_CELL;
                        cells++;
                    }
                }
            }
        }
    }
    for (uint32_t x = 100; x < EDGE - 100; x++) {
        if (x % 64 >= 8) {
            map->terrain[(EDGE / 2) * EDGE + x] = 1;
            map->resourceAmounts[(EDGE / 2) * EDGE + x] = 0;
        }
    }
    CHECK(mapListFields(map));
    return map->fieldCount;
}

/* Writes the largest map as a package of the copied game and returns its count of ore cells. */
static uint32_t writeLargestMap(const GameDefinitions* definitions, uint32_t cellCap) {
    static GameMap map;
    map = (GameMap){0};
    CHECK(mapCreateEmpty(&map, EDGE, EDGE));
    snprintf(map.title, sizeof map.title, "The Largest");
    snprintf(map.terrainSet, sizeof map.terrainSet, "highland");
    map.weightsPerCell = 2;
    map.playerCount = PLAYERS;
    for (uint32_t player = 0; player < PLAYERS; player++) {
        snprintf(map.players[player].name, sizeof map.players[player].name, "Player %u",
                 player + 1);
    }
    uint32_t fields = paintMap(&map, cellCap);
    addBase(&map, definitions, 0, 0, 0);
    addBase(&map, definitions, 1, EDGE - BASE_EDGE, 0);
    addBase(&map, definitions, 2, 0, EDGE - BASE_EDGE);
    addBase(&map, definitions, 3, EDGE - BASE_EDGE, EDGE - BASE_EDGE);
    char path[1024];
    snprintf(path, sizeof path, "%s/maps/largest.phx", GAME);
    char error[512];
    double start = secondsNow();
    bool written = mapPackageWrite(path, &map, definitions, NULL, error, sizeof error);
    if (!written) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(written);
    printf("map of %ux%u cells with %u cells of ore and %u units written in %.0f ms\n", EDGE, EDGE,
           fields, map.unitCount, (secondsNow() - start) * 1000.0);
    mapRelease(&map);
    return fields;
}

static MatchSettings largestSettings(void) {
    MatchSettings settings = {.gameFolder = GAME, .mapName = "largest", .seed = 512};
    settings.opponentCount = PLAYERS;
    for (uint32_t player = 0; player < PLAYERS; player++) {
        settings.opponents[player] = (MatchOpponent){(uint8_t)player, "standard", OPPONENT_NORMAL};
    }
    return settings;
}

static Match* startMatch(const MatchSettings* settings) {
    Match* match = calloc(1, sizeof *match);
    CHECK(match != NULL);
    bool started = matchStart(match, settings);
    if (!started) {
        fprintf(stderr, "%s\n", match->error);
    }
    CHECK(started);
    return match;
}

static void endMatch(Match* match) {
    CHECK(matchEnd(match));
    free(match);
}

/* Counts the harvesters that carry ore or gather it, which shows that they found fields. */
static uint32_t busyHarvesters(const World* world) {
    uint32_t busy = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        Handle entity = poolHandleAt(&world->entities, index);
        const EntityRecord* record = worldEntity(world, entity);
        busy += record != NULL && (record->components & COMPONENT_HARVESTER) &&
                (world->harvesters[index].cargo > 0 ||
                 world->harvesters[index].state == HARVESTER_GATHERING);
    }
    return busy;
}

/* Plays the reference game, measuring every tick, and saves it halfway. */
static void playReference(uint32_t fields) {
    MatchSettings settings = largestSettings();
    double start = secondsNow();
    Match* match = startMatch(&settings);
    double started = secondsNow() - start;
    CHECK(match->world.grid.width == EDGE && match->world.resources.count == fields);
    printf("match started in %.0f ms; world memory %.1f MB; snapshot %.2f MB\n", started * 1000.0,
           (double)match->world.arena.capacity / (1024.0 * 1024.0),
           (double)sizeof(WorldSnapshot) / (1024.0 * 1024.0));
    WorldSnapshot* snapshot = malloc(sizeof *snapshot);
    CHECK(snapshot != NULL);
    double total = 0.0;
    double longest = 0.0;
    uint32_t longestTick = 0;
    double publishing = 0.0;
    char path[1024];
    snprintf(path, sizeof path, "%s/largest.phs", PHANTOM_TEST_OUTPUT);
    while (match->world.tick < GAME_TICKS) {
        if (match->world.tick == SAVE_TICK) {
            char error[MATCH_ERROR_CAPACITY];
            double saveStart = secondsNow();
            CHECK(matchSave(match, path, NULL, error, sizeof error));
            double saveTime = secondsNow() - saveStart;
            FILE* saved = fopen(path, "rb");
            CHECK(saved != NULL && fseek(saved, 0, SEEK_END) == 0);
            long savedSize = ftell(saved);
            fclose(saved);
            printf("saved at tick %u in %.0f ms, %.0f KB\n", SAVE_TICK, saveTime * 1000.0,
                   (double)savedSize / 1024.0);
        }
        double tickStart = secondsNow();
        matchStep(match);
        double spent = secondsNow() - tickStart;
        total += spent;
        if (spent > longest) {
            longest = spent;
            longestTick = match->world.tick;
        }
        double publishStart = secondsNow();
        worldPublish(&match->world, snapshot);
        publishing += secondsNow() - publishStart;
        referenceHashes[match->world.tick] = worldHash(&match->world);
    }
    uint32_t busy = busyHarvesters(&match->world);
    printf("%u ticks with four opponents: average %.3f ms, longest %.3f ms on tick %u; "
           "publishing %.3f ms; %u harvesters busy\n",
           GAME_TICKS, total * 1000.0 / GAME_TICKS, longest * 1000.0, longestTick,
           publishing * 1000.0 / GAME_TICKS, busy);
    CHECK(busy >= PLAYERS * HARVESTERS_PER_PLAYER / 2);
    for (uint32_t number = 0; number < match->opponentCount; number++) {
        CHECK(opponentErrorCount(match->opponents[number]) == 0);
    }
    free(snapshot);
    endMatch(match);
}

/*
 * Lets a crowd of new harvesters, spread over the map, look for their
 * fields in one pass of the harvest system, which is where the search for
 * the nearest field costs the most, and prints the time it took.
 */
static void measureFieldSearch(Match* match) {
    World* world = &match->world;
    uint16_t harvester = typeNamed(&world->definitions, "harvester");
    uint32_t spawned = 0;
    for (uint32_t number = 0; number < SEARCHING_HARVESTERS; number++) {
        uint32_t x = 70 + (number % 16) * 23;
        uint32_t y = 70 + (number / 16) * 23;
        spawned += !handleIsNone(worldSpawnNear(world, harvester, 0, (int32_t)x, (int32_t)y, 0));
    }
    double start = secondsNow();
    harvestResources(world);
    double spent = secondsNow() - start;
    uint32_t heading = 0;
    for (uint32_t index = 0; index < WORLD_MAX_ENTITIES; index++) {
        heading += world->harvesters[index].state == HARVESTER_TO_FIELD;
    }
    printf("%u new harvesters found their fields in %.3f ms\n", spawned, spent * 1000.0);
    CHECK(spawned == SEARCHING_HARVESTERS && heading >= spawned);
}

/* The game saved halfway plays on to the same hash on every tick. */
static void playFromSave(void) {
    char path[1024];
    snprintf(path, sizeof path, "%s/largest.phs", PHANTOM_TEST_OUTPUT);
    MatchSettings settings = {.gameFolder = GAME, .loadPath = path};
    double start = secondsNow();
    Match* match = startMatch(&settings);
    printf("loaded in %.0f ms\n", (secondsNow() - start) * 1000.0);
    CHECK(match->world.tick == SAVE_TICK);
    bool same = worldHash(&match->world) == referenceHashes[SAVE_TICK];
    while (same && match->world.tick < GAME_TICKS) {
        matchStep(match);
        same = worldHash(&match->world) == referenceHashes[match->world.tick];
    }
    CHECK(same && match->world.tick == GAME_TICKS);
    measureFieldSearch(match);
    endMatch(match);
}

/*
 * A map one cell wider than the largest is refused, from a map.lua as from
 * a package, and the reason names the limit.
 */
static void testTooLarge(const GameDefinitions* definitions) {
    static GameMap map;
    map = (GameMap){0};
    char error[512];
    CHECK(!mapLoadFolder(PHANTOM_FIXTURE_FOLDER "/tooLargeMap", definitions, &map, error,
                         sizeof error));
    printf("refused: %s\n", error);
    CHECK(strstr(error, "at most 512 cells") != NULL);

    /* A package carries the same description, which the loader reads before the cells. */
    char* description = mapReadFolderFile(PHANTOM_FIXTURE_FOLDER "/tooLargeMap", "map.lua");
    CHECK(description != NULL);
    char path[1024];
    snprintf(path, sizeof path, "%s/tooLarge.phx", PHANTOM_TEST_OUTPUT);
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    CHECK(mz_zip_writer_init_file(&zip, path, 0));
    CHECK(mz_zip_writer_add_mem(&zip, "map.lua", description, strlen(description),
                                MZ_DEFAULT_COMPRESSION));
    CHECK(mz_zip_writer_finalize_archive(&zip) && mz_zip_writer_end(&zip));
    free(description);
    CHECK(!mapPackageLoad(path, definitions, &map, error, sizeof error));
    printf("refused: %s\n", error);
    CHECK(strstr(error, "at most 512 cells") != NULL);
}

int main(int argumentCount, char** arguments) {
    uint32_t cellCap = EDGE * EDGE;
    if (argumentCount > 1) {
        cellCap = (uint32_t)strtoul(arguments[1], NULL, 10);
    }
    static GameDefinitions definitions;
    char error[512];
    bool loaded = definitionsLoad(GAME, &definitions, error, sizeof error);
    if (!loaded) {
        fprintf(stderr, "%s\n", error);
    }
    CHECK(loaded);
    uint32_t fields = writeLargestMap(&definitions, cellCap);
    playReference(fields);
    playFromSave();
    testTooLarge(&definitions);
    return EXIT_SUCCESS;
}
